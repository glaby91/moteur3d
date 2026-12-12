#pragma once
#include "../moteur3d_v17_render.h"
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QFont>
#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <utility>
namespace cse::v17render::snail {
// Exact submitted resident geometry. Count each source triangle once even
// when several receiver patches reuse it. Never fabricate rejected/locked IDs.
// This diagnostic is deliberately independent of scene objects and BVH.
inline std::vector<SnailMarker> collect(const Request& req,const m3d::Camera& cam,
                                      const m3d::EscargotPacketBuild& plan,bool cached){
    std::vector<SnailMarker> result;
    if(!req.snailVision||!req.scene||!plan.resident.enabled||
       !plan.rasterProjected||req.width<=0||req.height<=0||cam.tanHalf<=0||cam.aspect<=0)return result;
    const auto& scene=req.scene->renderScene;
    const auto& owner=scene.escargotReceiverIds;
    if(owner.size()!=scene.obj.size())return result;
    struct Bounds{m3d::V lo{},hi{};uint32_t count=0;};
    std::map<uint32_t,Bounds> sources;
    std::set<std::pair<uint32_t,uint32_t>> seen;
    std::set<size_t> seenTriangles;
    for(const auto& block:plan.resident.blocks){
        if(!block.count||size_t(block.first)>=owner.size()||
           size_t(block.count)>owner.size()-block.first||
           !seen.emplace(block.first,block.count).second)continue;
        for(uint32_t k=0;k<block.count;++k){
            const size_t i=size_t(block.first)+k;
            if(!seenTriangles.insert(i).second)continue;
            const uint32_t id=owner[i];
            if(!id)continue;
            const auto& obj=scene.obj[i];
            auto& box=sources[id];
            if(!box.count){box.lo=obj.mn;box.hi=obj.mx;}
            else{
                box.lo={std::min(box.lo.x,obj.mn.x),std::min(box.lo.y,obj.mn.y),std::min(box.lo.z,obj.mn.z)};
                box.hi={std::max(box.hi.x,obj.mx.x),std::max(box.hi.y,obj.mx.y),std::max(box.hi.z,obj.mx.z)};
            }
            ++box.count;
        }
    }
    for(const auto& entry:sources){
        const auto& b=entry.second;
        const m3d::V top{(b.lo.x+b.hi.x)*.5f,b.hi.y,(b.lo.z+b.hi.z)*.5f};
        const auto q=top-cam.eye;
        const float z=m3d::dot(q,cam.f);
        if(!std::isfinite(z)||z<.08f)continue;
        const float x=(.5f+.5f*m3d::dot(q,cam.r)/(z*cam.tanHalf))*req.width;
        const float y=(.5f-.5f*m3d::dot(q,cam.u)*cam.aspect/(z*cam.tanHalf))*req.height;
        if(!std::isfinite(x)||!std::isfinite(y)||x<0||y<0||x>=req.width||y>=req.height)continue;
        result.push_back({x,y,entry.first,b.count,cached});
    }
    return result;
}
// Small vector glyph rather than emoji/font dependency; used by preview
// QImage and independent native overlay. Green = selected, blue = entire cached plan reused. Counts are
// submitted source triangles, not inferred visibility or ray counts.
inline void paintMarkers(QPainter& p,const QSize& size,const std::vector<SnailMarker>& markers,
                         float sx=1.f,float sy=1.f){
    if(size.width()<=0||size.height()<=0)return;
    p.save();p.setRenderHint(QPainter::Antialiasing,true);
    QFont font=p.font();font.setPixelSize(11);p.setFont(font);
    // Screen-space bins keep labels apart without touching the render plan.
    struct Group { double x=0,y=0; uint64_t triangles=0,count=0; bool cached=false; };
    std::map<std::pair<int,int>,Group> groups;
    uint64_t totalTriangles=0,cachedSources=0;
    constexpr int cellW=88,cellH=49;
    const int usableH=std::max(1,size.height()-76);
    const int usableW=std::max(1,size.width()-8);
    for(const auto& marker:markers){
        if(!std::isfinite(marker.x)||!std::isfinite(marker.y))continue;
        const float x=std::clamp(marker.x*sx,0.f,float(usableW-1));
        const float y=std::clamp(marker.y*sy-30.f,0.f,float(usableH-1));
        auto& g=groups[{int(x)/cellW,int(y)/cellH}];
        g.x+=x;g.y+=y;g.triangles+=marker.triangles;++g.count;
        g.cached=g.count==1?marker.cached:(g.cached&&marker.cached);
        totalTriangles+=marker.triangles;cachedSources+=marker.cached?1:0;
    }
    for(const auto& entry:groups){
        const auto& g=entry.second;
        const int col=entry.first.first,row=entry.first.second;
        // Fixed cell centres guarantee separation between adjacent full cells.
        const float x=std::min(float(col*cellW+cellW/2),float(std::max(44,size.width()-44)));
        const float y=std::min(float(30+row*cellH+13),float(std::max(30,size.height()-67)));
        p.save();
        p.setPen(QPen(QColor(160,180,190,115),1));
        p.drawLine(QPointF(x,y),QPointF(g.x/g.count,g.y/g.count+30));
        p.translate(x,y);
        const QColor c=g.cached?QColor(83,190,255):QColor(104,238,115);
        p.setPen(QPen(QColor(16,24,30,220),2));p.setBrush(c);
        p.drawRoundedRect(QRectF(-11,1,23,5),2,2);
        p.drawEllipse(QRectF(-10,-10,17,17));
        p.drawEllipse(QRectF(7,-3,6,8));
        p.setPen(QPen(QColor(20,65,48),1.3));p.setBrush(Qt::NoBrush);
        QPainterPath shell; shell.moveTo(-2,-2);shell.cubicTo(4,-8,8,2,0,4);shell.cubicTo(-9,6,-13,-5,-5,-8);p.drawPath(shell);
        p.setPen(QPen(c,1.5));p.drawLine(QPointF(9,-1),QPointF(8,-8));p.drawLine(QPointF(12,-1),QPointF(15,-7));
        const QString label=QStringLiteral("%1 / %2t").arg(qulonglong(g.count)).arg(qulonglong(g.triangles));
        const QRectF labelRect(-42,9,84,15);
        p.fillRect(labelRect,QColor(10,18,24,220));p.setPen(Qt::white);
        p.drawText(labelRect,Qt::AlignCenter,p.fontMetrics().elidedText(label,Qt::ElideRight,80));
        p.restore();
    }
    const QRectF hud(7,std::max(0,size.height()-48),std::max(0,std::min(550,size.width()-14)),42);
    p.fillRect(hud,QColor(10,18,24,225));p.setPen(Qt::white);
    const QString summary=QStringLiteral("SNAIL VISION | %1 sources | %2 groupes | %3 tri")
        .arg(qulonglong(markers.size())).arg(qulonglong(groups.size())).arg(qulonglong(totalTriangles));
    p.drawText(hud.adjusted(6,0,-6,-22),Qt::AlignVCenter,p.fontMetrics().elidedText(summary,Qt::ElideRight,int(std::max(0.0,hud.width()-12))));
    p.setPen(QColor(83,190,255));
    const QString legend=QStringLiteral("Bleu : cache (%1)   Vert : nouvelle sélection (%2)")
        .arg(qulonglong(cachedSources)).arg(qulonglong(markers.size()-cachedSources));
    p.drawText(hud.adjusted(6,20,-6,0),Qt::AlignVCenter,p.fontMetrics().elidedText(legend,Qt::ElideRight,int(std::max(0.0,hud.width()-12))));
    p.restore();
}
inline void paint(QImage& image,const std::vector<SnailMarker>& markers){
    if(image.isNull())return;
    QPainter p(&image);paintMarkers(p,image.size(),markers);
}
}
