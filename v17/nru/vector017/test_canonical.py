from canonical import Atlas,Region,Patch
from PIL import Image

def run():
    im=Image.new('RGBA',(16,8),'red')
    im.paste('blue',(8,0,16,8))
    atlas=Atlas(im,{'red':Region((0,0,8,8)),'blue':Region((8,0,16,8))})
    base=Patch('red',(0,0,8,8),(1,0,0,0,1,0))
    mask=Image.new('L',(8,8),0);mask.paste(255,(0,0,4,8))
    top=Patch('blue',(0,0,8,8),(1,0,0,0,1,0),1,mask)
    second=Patch('red',(8,0,16,8),(1,0,-8,0,1,0))
    image=atlas.compose((16,8),[top,base,second])
    assert image.getpixel((1,1))==(0,0,255,255)
    assert image.getpixel((6,1))==(255,0,0,255)
    assert image.getpixel((12,1))==(255,0,0,255)
    clip=Patch('blue',(-4,0,4,8),(1,0,4,0,1,0))
    assert atlas.compose((8,8),[clip]).getbbox()==(0,0,4,8)
    try:Atlas(im,{'bad':Region((0,0,17,8))})
    except ValueError:pass
    else:raise AssertionError('invalid atlas accepted')
    print('NRU canonical atlas checks passed')
if __name__=='__main__':run()
