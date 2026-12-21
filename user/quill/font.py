# Optional regeneration, Python + Pillow
from PIL import Image,ImageFont,ImageDraw
f=ImageFont.truetype("DejaVuSansMono.ttf",16,layout_engine=ImageFont.Layout.BASIC)
with open("src/font.raw","wb") as out:
    for code in [*range(32,256),*range(1024,1280),*range(0x2000,0x2070),0x25a1,0x2116]:
        im=Image.new("L",(10,20))
        ImageDraw.Draw(im).text((0,0),chr(code),font=f,fill=255)
        out.write(im.tobytes())
