from compose import Image, Layer, compose, nearest

def run():
    views={(0,0):Image.new('RGBA',(8,8),'red'),(270,0):Image.new('RGBA',(8,8),'blue'),
           (0,60):Image.new('RGBA',(8,8),'green')}
    assert nearest(views,359,0)==nearest(views,-1,0)==(0,0)
    assert nearest(views,1,55)==(0,60)
    front=Layer(views,(8,8),(8,8),order=1,zone=((0,0),(.45,0),(.45,1),(0,1)),
                decal=Image.new('RGBA',(2,2),'white'),gain=.5)
    background=Layer(views,(8,8),(16,16))
    result=compose((16,16),[front,background],270)
    assert result.getpixel((1,1))==(0,0,255,255)
    assert result.getpixel((5,5))==(128,128,128,255)
    assert result.getpixel((10,5))==(0,0,255,255)
    assert views[270,0].getpixel((1,1))==(0,0,255,255)
    assert compose((16,16),[Layer(views,(0,0),(8,4),rotation=90)]).getbbox()==(0,0,2,4)
    assert compose((16,16),[Layer(views,(-30,0),(8,8))]).getbbox() is None
    overlay=Layer({(0,0):Image.new('RGBA',(8,8),(0,0,255,128))},(8,8),(8,8),order=1)
    assert compose((16,16),[overlay,background]).getpixel((8,8))==(127,0,128,255)
    print('NRU 017 2D checks passed')

if __name__=='__main__': run()
