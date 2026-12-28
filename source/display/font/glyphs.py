"""Generate the Native framebuffer font. Licence in ../../menu/ubuntu-font-licence.txt."""
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont
data=bytearray()
glyphs=[]
# Hinted sizes for the compact controls, plus the 64 px master.
for size in (64,11,12,13,14):
    font=ImageFont.truetype('/usr/share/fonts/truetype/ubuntu/Ubuntu-M.ttf',size)
    for ch in [chr(x) for x in range(32,127)]+['°']:
        l,t,r,b=font.getbbox(ch,anchor='ls')
        im=Image.new('L',(r-l,b-t))
        ImageDraw.Draw(im).text((-l,-t),ch,font=font,fill=255,anchor='ls')
        glyphs.append((len(data),l,t,r-l,b-t,round(font.getlength(ch)*(1 if size==64 else 64))))
        data.extend(im.tobytes())
with Path(__file__).with_name('glyphs.h').open('w') as f:
    print('// Ubuntu Medium, Canonical Ltd. See ../../menu/ubuntu-font-licence.txt.',file=f)
    print('typedef struct {unsigned at; int left,top,w,h,advance;} Glyph;',file=f)
    print('static const Glyph glyphs[]={',file=f)
    for g in glyphs:print('{'+','.join(map(str,g))+'},',file=f)
    print('};\nstatic const unsigned char coverage[]={',file=f)
    for i in range(0,len(data),32):print(','.join(map(str,data[i:i+32]))+',',file=f)
    print('};',file=f)
