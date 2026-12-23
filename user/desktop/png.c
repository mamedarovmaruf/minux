#include "png.h"
#include "fat.h"
#include "kstring.h"
#include "tinfl.h"
#include "pngle.h"

#define READ_SIZE (32u * 1024)
#define FILE_LIMIT (32u * 1024 * 1024)
_Static_assert(PNG_MAX_WIDTH * PNG_MAX_HEIGHT <= MAX_PIXELS, "PNG staging buffer");

enum phase { SIGNATURE, HEADER, DATA, CHECKSUM, END };
enum chunk {
    IHDR = 0x49484452, PLTE = 0x504c5445, TRNS = 0x74524e53,
    IDAT = 0x49444154, IEND = 0x49454e44
};

static struct {
    pngle_t rows;
    tinfl_decompressor inflater;
    uint8_t dictionary[TINFL_LZ_DICT_SIZE];
    unsigned write;
    int started, finished, drain;
    enum phase phase;
    uint32_t type, remaining, crc, file_id;
    uint8_t input[READ_SIZE + 13];
    unsigned pos, end, offset;
    int eof;
} stream;

int png_busy(void) { return stream.offset != 0; }
void png_reset(void) { stream.offset = 0; }

int png_progress(void) {
    const pngle_t *p = &stream.rows;
    return p->channels ? p->pixels * 100 / (p->hdr.width * p->hdr.height) : 0;
}

static uint32_t be32(const uint8_t *p) {
    return (uint32_t)p[0]<<24 | p[1]<<16 | p[2]<<8 | p[3];
}

static uint32_t crc32(uint32_t crc, const uint8_t *p, unsigned n) {
    static const uint32_t table[] = {
        0,0x1db71064,0x3b6e20c8,0x26d930ac,0x76dc4190,0x6b6b51f4,0x4db26158,0x5005713c,
        0xedb88320,0xf00f9344,0xd6d6a3e8,0xcb61b38c,0x9b64c2b0,0x86d3d2d4,0xa00ae278,0xbdbdf21c
    };
    while (n--) {
        crc ^= *p++;
        crc = (crc >> 4) ^ table[crc & 15];
        crc = (crc >> 4) ^ table[crc & 15];
    }
    return crc;
}

static enum label read_header(const uint8_t *p) {
    pngle_t *r = &stream.rows;
    unsigned w = be32(p), h = be32(p+4), depth = p[8], type = p[9];
    if (!w || !h) return BAD_IMAGE;
    if (w > PNG_MAX_WIDTH || h > PNG_MAX_HEIGHT) return LARGE_IMAGE;
    if (p[10] || p[11] || p[12] > 1) return UNSUPPORTED_IMAGE;
    static const uint8_t channels[] = {1,0,3,1,2,0,4};
    if (type >= sizeof(channels) || !channels[type]) return BAD_IMAGE;
    if (depth != 8 && depth != 16 &&
        !((type == 0 || type == 3) && (depth == 1 || depth == 2 || depth == 4))) return BAD_IMAGE;
    if (type == 3 && depth == 16) return BAD_IMAGE;
    r->hdr.width = w;
    r->hdr.height = h;
    r->hdr.depth = depth;
    r->hdr.color_type = type;
    r->channels = channels[type];
    return set_interlace_pass(r,p[12]) < 0 ? BAD_IMAGE : LABEL_COUNT;
}

static enum label begin_chunk(const uint8_t *p) {
    pngle_t *r = &stream.rows;
    unsigned n = be32(p), color = r->hdr.color_type;
    if (n > FILE_LIMIT) return BAD_IMAGE;
    for (unsigned i = 4; i < 8; i++)
        if ((p[i]|32) < 'a' || (p[i]|32) > 'z') return BAD_IMAGE;
    if (p[6] & 32) return BAD_IMAGE;
    uint32_t type = be32(p+4);
    if (!r->channels && type != IHDR) return BAD_IMAGE;
    if (stream.started && !stream.finished && type != IDAT) return BAD_IMAGE;
    if (type == IDAT && stream.started && stream.type != IDAT) return BAD_IMAGE;
    switch (type) {
    case IHDR:
        if (r->channels || n != 13) return BAD_IMAGE;
        break;
    case PLTE:
        if (stream.started || r->n_palettes || r->n_trans_palettes || !(color & 2) ||
            !n || n % 3 || n > sizeof(r->palette)) return BAD_IMAGE;
        if (color == 3 && n/3 > (1u << r->hdr.depth)) return BAD_IMAGE;
        r->n_palettes = n/3;
        break;
    case TRNS:
        if (stream.started || r->n_trans_palettes || !n || (color & 4)) return BAD_IMAGE;
        if (color == 3 ? n > r->n_palettes : n != (color == 0 ? 2u : 6u)) return BAD_IMAGE;
        r->n_trans_palettes = color == 3 ? n : 1;
        break;
    case IDAT:
        if (color == 3 && !r->n_palettes) return BAD_IMAGE;
        if (stream.finished && n) return BAD_IMAGE;
        stream.started = 1;
        break;
    case IEND:
        if (n || !stream.finished || r->pixels != r->hdr.width*r->hdr.height) return BAD_IMAGE;
        break;
    default:
        if (!(p[4] & 32)) return UNSUPPORTED_IMAGE;
    }
    stream.type = type;
    stream.remaining = n;
    stream.crc = crc32(~0u,p+4,4);
    stream.phase = n ? DATA : CHECKSUM;
    return LABEL_COUNT;
}

/* Return to the compositor after one FAT read or two dictionary windows.
   Keep the final partial header across block boundaries. Never allocate
   according to a chunk length or inflate beyond the last Adam7 pixel. */
enum label png_step(const char *name, uint8_t *rgb, struct png_image *image) {
    if (!png_busy()) {
        kmemset(&stream,0,sizeof(stream));
        stream.rows.rgb = rgb;
        stream.file_id = 2166136261u;
        tinfl_init(&stream.inflater);
    }
    int read = 0;
    unsigned produced = 0;
    for (;;) {
        unsigned available = stream.end-stream.pos;
        unsigned need = stream.phase == CHECKSUM ? 4 : stream.phase == DATA ?
                        (stream.type == IHDR ? 13 : stream.drain ? 0 : 1) :
                        stream.phase == END ? 1 : 8;
        if (available < need && !stream.eof) {
            if (read) return LOADING_IMAGE;
            for (unsigned i = 0; i < available; i++) stream.input[i] = stream.input[stream.pos+i];
            int n = fat_read(name,stream.offset,stream.input+available,READ_SIZE);
            if (n < 0) return n == FAT_ERR_NOTFOUND ? MISSING_FILE : IO_ERROR;
            if ((unsigned)n > FILE_LIMIT-stream.offset) return LARGE_IMAGE;
            stream.offset += n;
            stream.eof = (unsigned)n < READ_SIZE;
            stream.pos = 0;
            stream.end = available+n;
            for (unsigned i = available; i < stream.end; i++)
                stream.file_id = (stream.file_id ^ stream.input[i])*16777619u;
            read = 1;
            continue;
        }
        const uint8_t *p = stream.input+stream.pos;
        pngle_t *r = &stream.rows;
        if (stream.phase == END) {
            if (available) return BAD_IMAGE;
            *image = (struct png_image){r->hdr.width,r->hdr.height,stream.file_id};
            return LABEL_COUNT;
        }
        if (available < need) return BAD_IMAGE;
        if (stream.phase == SIGNATURE) {
            if (be32(p) != 0x89504e47 || be32(p+4) != 0x0d0a1a0a) return UNSUPPORTED_IMAGE;
            stream.phase = HEADER;
        } else if (stream.phase == HEADER) {
            enum label error = begin_chunk(p);
            if (error != LABEL_COUNT) return error;
        } else if (stream.phase == CHECKSUM) {
            if (be32(p) != ~stream.crc) return BAD_IMAGE;
            stream.phase = stream.type == IEND ? END : HEADER;
        } else {
            size_t n = available < stream.remaining ? available : stream.remaining;
            if (stream.type == IHDR) {
                enum label error = read_header(p);
                if (error != LABEL_COUNT) return error;
            } else if (stream.type == PLTE) {
                kmemcpy(r->palette + (3*r->n_palettes-stream.remaining),p,n);
            } else if (stream.type == TRNS) {
                unsigned size = r->hdr.color_type == 3 ? r->n_trans_palettes :
                                r->hdr.color_type == 0 ? 2 : 6;
                kmemcpy(r->trans_palette + (size-stream.remaining),p,n);
            } else if (stream.type == IDAT) {
                uint8_t *out = stream.dictionary + stream.write;
                size_t len = sizeof(stream.dictionary)-stream.write;
                tinfl_status status = tinfl_decompress(&stream.inflater,p,&n,stream.dictionary,out,&len,
                    TINFL_FLAG_HAS_MORE_INPUT | TINFL_FLAG_PARSE_ZLIB_HEADER);
                if (status < 0 || pngle_on_data(r,out,len) < 0) return BAD_IMAGE;
                stream.write = (stream.write+len) % sizeof(stream.dictionary);
                produced += len;
                stream.finished = status == TINFL_STATUS_DONE;
                stream.drain = status == TINFL_STATUS_HAS_MORE_OUTPUT;
                if (stream.finished && n != stream.remaining) return BAD_IMAGE;
                if (!n && !len && available && stream.remaining) return BAD_IMAGE;
            }
            stream.crc = crc32(stream.crc,p,n);
            stream.remaining -= n;
            if (!stream.remaining && !stream.drain) stream.phase = CHECKSUM;
            need = n;
        }
        stream.pos += need;
        if (produced >= 2*TINFL_LZ_DICT_SIZE) return LOADING_IMAGE;
    }
}
