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
    // Each original triangle is owned by exactly one object. Merge submitted
    // intervals before scanning; no per-triangle tree node allocation.
    std::vector<std::pair<size_t,size_t>> intervals;
    intervals.reserve(plan.resident.blocks.size());
    for(const auto& block:plan.resident.blocks){
        if(!block.count||size_t(block.first)>=owner.size()||
           size_t(block.count)>owner.size()-block.first)continue;
        intervals.emplace_back(block.first,size_t(block.first)+block.count);
    }
    std::sort(intervals.begin(),intervals.end());
    std::vector<Bounds> sources(req.scene->objects.size()+1);
    auto scan=[&](size_t begin,size_t end){
        for(size_t i=begin;i<end;++i){
            const uint32_t id=owner[i];if(!id||id>=sources.size())continue;
            const auto& obj=scene.obj[i];auto& box=sources[id];
            if(!box.count){box.lo=obj.mn;box.hi=obj.mx;}
            else{
                box.lo={std::min(box.lo.x,obj.mn.x),std::min(box.lo.y,obj.mn.y),std::min(box.lo.z,obj.mn.z)};
                box.hi={std::max(box.hi.x,obj.mx.x),std::max(box.hi.y,obj.mx.y),std::max(box.hi.z,obj.mx.z)};
            }
            ++box.count;
        }
    };
    if(!intervals.empty()){
        size_t begin=intervals[0].first,end=intervals[0].second;
        for(size_t k=1;k<intervals.size();++k){
            if(intervals[k].first<=end)end=std::max(end,intervals[k].second);
            else{scan(begin,end);begin=intervals[k].first;end=intervals[k].second;}
        }
        scan(begin,end);
    }
    for(size_t id=1;id<sources.size();++id){
        const auto& b=sources[id];if(!b.count)continue;
        const m3d::V top{(b.lo.x+b.hi.x)*.5f,b.hi.y,(b.lo.z+b.hi.z)*.5f};
        const auto q=top-cam.eye;
        const float z=m3d::dot(q,cam.f);
        if(!std::isfinite(z)||z<.08f)continue;
        const float x=(.5f+.5f*m3d::dot(q,cam.r)/(z*cam.tanHalf))*req.width;
        const float y=(.5f-.5f*m3d::dot(q,cam.u)*cam.aspect/(z*cam.tanHalf))*req.height;
        if(!std::isfinite(x)||!std::isfinite(y)||x<0||y<0||x>=req.width||y>=req.height)continue;
        result.push_back({x,y,uint32_t(id),b.count,cached});
    }
    return result;
}
// Small vector glyph rather than emoji/font dependency; used by preview
// QImage and independent native overlay. Green = selected, blue = entire cached plan reused. Counts are
// submitted source triangles, not inferred visibility or ray counts.
inline void paintGlyph(QPainter& p,bool cached,uint32_t triangles){
        const QColor c=cached?QColor(83,190,255):QColor(104,238,115);
        p.setPen(QPen(QColor(16,24,30,220),2.5));p.setBrush(c);
        p.drawRoundedRect(QRectF(-13,2,27,6),3,3);
        p.drawEllipse(QRectF(-11,-11,19,19));
        p.drawEllipse(QRectF(8,-3,7,9));
        p.setPen(QPen(QColor(20,65,48),1.4));p.setBrush(Qt::NoBrush);
        QPainterPath shell; shell.moveTo(-2,-2);shell.cubicTo(4,-8,8,2,0,4);shell.cubicTo(-9,6,-13,-5,-5,-8);p.drawPath(shell);
        p.setPen(QPen(c,2));p.drawLine(QPointF(11,-1),QPointF(9,-9));p.drawLine(QPointF(13,-1),QPointF(17,-8));
        const QString label=QString::number(triangles)+QStringLiteral(" tri");
        const QRectF labelRect(-28,10,56,15);p.fillRect(labelRect,QColor(10,18,24,215));p.setPen(Qt::white);p.drawText(labelRect,Qt::AlignCenter,label);
}
inline void paintMarkers(QPainter& p,const QSize& size,const std::vector<SnailMarker>& markers,
                         float sx=1.f,float sy=1.f){
    if(size.width()<=0||size.height()<=0)return;
    p.save();p.setRenderHint(QPainter::Antialiasing,true);
    QFont font=p.font();font.setPixelSize(11);p.setFont(font);
    for(const auto& marker:markers){
        p.save();
        p.translate(std::clamp(marker.x*sx,18.f,float(std::max(18,size.width()-18))),
                    std::clamp(marker.y*sy-17.f,14.f,float(std::max(14,size.height()-23))));
        // Cache rasterized glyphs/labels, bounded per render thread. No cache
        // for transformed/HiDPI painter: preserve vector quality in that path.
        struct GlyphCache{QString font;std::map<std::pair<bool,uint32_t>,QImage> tiles;};
        static thread_local GlyphCache cache;
        if(cache.font!=font.toString()){cache.font=font.toString();cache.tiles.clear();}
        const auto transform=p.deviceTransform();
        if(std::abs(transform.m11()-1.)<1e-6&&std::abs(transform.m22()-1.)<1e-6&&
           std::abs(transform.m12())<1e-6&&std::abs(transform.m21())<1e-6){
            const auto key=std::make_pair(marker.cached,marker.triangles);
            auto it=cache.tiles.find(key);
            if(it==cache.tiles.end()){
                if(cache.tiles.size()>=512)cache.tiles.clear();
                QImage tile(60,40,QImage::Format_ARGB32_Premultiplied);
                tile.fill(Qt::transparent);QPainter q(&tile);
                q.setRenderHint(QPainter::Antialiasing,true);q.setFont(font);q.translate(30,14);
                paintGlyph(q,marker.cached,marker.triangles);q.end();
                it=cache.tiles.emplace(key,std::move(tile)).first;
            }
            p.drawImage(QPointF(-30,-14),it->second);
        }else paintGlyph(p,marker.cached,marker.triangles);
        p.restore();
    }
    p.setPen(Qt::white);p.fillRect(QRectF(7,size.height()-30,250,23),QColor(10,18,24,210));
    p.drawText(QRectF(13,size.height()-30,240,23),Qt::AlignVCenter,
        QStringLiteral("SNAIL VISION | %1 sources à l’écran").arg(qulonglong(markers.size())));
    p.restore();
}
inline void paint(QImage& image,const std::vector<SnailMarker>& markers){
    if(image.isNull())return;
    QPainter p(&image);paintMarkers(p,image.size(),markers);
}
}
