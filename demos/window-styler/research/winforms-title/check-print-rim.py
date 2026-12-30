from pathlib import Path
from collections import Counter
import sys
from PIL import Image, ImageChops

# Compare the actual full-content output to the host's window DC, excluding
# the outermost OS stroke. The traffic lights must retain their own colors.
root=Path(sys.argv[1])
expected={
    'initial': ((237,200,145), (0,0,0)),
    'custom': ((32,53,87), (176,237,67)),
    'text': ((32,53,87), (250,163,48)),
    'dark': ((32,32,32), (255,255,255)),
    'darktext': ((32,32,32), (176,237,67)),
    'light': ((243,243,243), (0,0,0))
}
for stage,(background,foreground) in expected.items():
    dc,printed,message=[Image.open(root/(stage+'-'+source+'.png')).convert('RGB') for source in ['direct','full','message']]
    assert dc.size==printed.size==message.size
    width,height=dc.size
    ink=dc.getpixel((width//4,8))
    assert ink==background,(stage,ink)
    # Infer the native band from the run of uniform pixels, independent of DPI.
    bottom=next(y for y in range(8,height) if dc.getpixel((width//4,y))!=ink)
    assert 16<=bottom<height//2
    x=width//4
    for image in [dc,printed,message]:
        assert all(image.getpixel((x,y))==ink for y in range(1,bottom)),stage
    box=(4,3,width-4,bottom)
    assert ImageChops.difference(printed,dc).crop(box).getbbox() is None,stage
    # WM_PRINT renders anti-aliased text to a memory DC. The window DC
    # and PrintWindow must still agree exactly, including all glyphs.
    delta=ImageChops.difference(message,dc).crop(box)
    assert max(high for low,high in delta.getextrema())<=1,stage
    sample=dc.crop((x,3,width-8,bottom))
    colors=Counter(sample.get_flattened_data() if hasattr(sample,'get_flattened_data') else sample.getdata())
    assert colors[foreground]>12,(stage,colors.most_common(3))
    for color in [(255,95,87),(150,150,150)]:
        assert color in [rgb for count,rgb in dc.crop((0,1,x,bottom)).getcolors(65536)],(stage,color)
    print('PASS',stage,'fill',background,'text',foreground,'uniform rows',bottom-1)
