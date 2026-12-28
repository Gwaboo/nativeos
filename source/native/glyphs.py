from PIL import Image,ImageDraw,ImageFont
f=ImageFont.truetype('/usr/share/fonts/truetype/ubuntu/UbuntuSansMono[wght].ttf',18)
f.set_variation_by_axes([520])
with open('glyphs.h','w') as out:
 print('static const unsigned short glyph[95][24]={',file=out)
 for x in range(32,127):
  im=Image.new('L',(12,24))
  ImageDraw.Draw(im).text((1,17),chr(x),font=f,fill=255,anchor='ls')
  print('{'+','.join(str(sum((im.getpixel((i,j))>=95)<<i for i in range(12))) for j in range(24))+'},',file=out)
 print('};',file=out)
