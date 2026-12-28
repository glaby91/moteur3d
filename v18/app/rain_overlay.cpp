#include "rain_overlay.h"
#include "../../engine/atmosphere/weather.h"
#include <QImage>
#include <QPainter>
#include <QPen>
#include <QLinearGradient>
#include <QColor>
#include <QPointF>
#include <cmath>
#include <algorithm>
#include <cstdint>

namespace cse::warp::viewer {
double requestedRain(const render::RenderRequest& r) {
    return atmosphere::rainStrength(r.options.rainMode,r.options.rainIntensity,
                                  r.options.rasterClouds,r.lighting.hourOfDay);
}
namespace {
double random01(uint32_t seed) {
    seed^=seed>>16;seed*=0x7feb352du;seed^=seed>>15;seed*=0x846ca68bu;seed^=seed>>16;
    return double(seed)/4294967296.;
}
double wrap(double v) { return v-std::floor(v); }
}
bool drawRain(QImage& image,const render::RenderRequest& r) {
    const double strength=requestedRain(r);
    if(image.isNull() || strength<=0)return false;
    const int w=image.width(),h=image.height();
    const int count=std::min(3000,int(double(w)*h/650.*strength));
    const double time=std::isfinite(r.options.weatherSeconds)?r.options.weatherSeconds:0.;
    const double night=(r.lighting.hourOfDay<6 || r.lighting.hourOfDay>20)?1.:0.;
    QPainter painter(&image);
    if(!painter.isActive())return false;
    painter.setRenderHint(QPainter::Antialiasing,true);
    for(int i=0;i<count;++i) {
        const auto seed=uint32_t(i)*747796405u+2891336453u;
        const double depth=.35+.65*random01(seed+1);
        const double y=wrap(random01(seed+2)+time*(.45+depth*.75))*h;
        const double x=wrap(random01(seed+3)-time*.12*depth)*w;
        const double scale=double(h)/768.;
        const double length=(3.+11.*depth*random01(seed+4))*scale;
        const double tilt=.16+.12*random01(seed+5);
        const int alpha=int((20.+35.*depth)*(.65+.35*random01(seed+6))*(1.-.2*night));
        const QPointF tail(x,y),head(x-length*tilt,y+length);
        QLinearGradient gradient(tail,head);
        gradient.setColorAt(0.,QColor(210,215,220,0));
        gradient.setColorAt(.65,QColor(210,215,220,alpha));
        gradient.setColorAt(1.,QColor(210,215,220,0));
        QPen pen(QBrush(gradient),std::max(.55,(.55+.45*depth)*scale));
        pen.setCapStyle(Qt::RoundCap);
        painter.setPen(pen);
        painter.drawLine(tail,head);
    }
    return true;
}
}
