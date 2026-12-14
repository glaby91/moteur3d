// NRU011 methods included in Engine.
    void loadImages011(){
        images=std::make_unique<ImageBank010>(scene.root/"image011.nri",scene.objs.size());
        imageFlags=loadFlags011(scene.root/"texture011.map",scene.objs.size());
    }
    const Mesh& textureMesh011(uint32_t family){
        bool hit=false;return meshes.get(family,[&](){return loadMesh(scene.root/"families"/fileid(family,".geo"),treeEnabled,primitives);},hit);
    }
    const std::vector<V>& uv011(uint32_t family,size_t count){
        bool hit=false;return uvCache.get(family,[&](){return loadUV011(scene.root/"families"/fileid(family,".uv11"),count);},hit);
    }
    bool eligibleColor011(const Obj& o,const Family& f,V c,const View& v)const{
        return f.mode!=0&&o.opacity==255&&c.z>12*o.radius&&v.f*o.radius/c.z<=32&&
            std::abs(c.x)<c.z*.45&&std::abs(c.y)<c.z*.45&&std::abs(v.forward.y)<.98;
    }
    static uint64_t digest011(const ColorTile011& t){
        uint64_t h=14695981039346656037ull;
        for(size_t i=0;i<4096;++i){h^=t.depth[i];h*=1099511628211ull;h^=t.rgb[i];h*=1099511628211ull;}
        return h;
    }
    void learnColors011(){
        struct Candidate{uint64_t key=0;uint32_t family=0,image=0;bool repeat=false;int yaw=0,elev=0;unsigned uses=0;};
        std::unordered_map<uint64_t,Candidate> candidates;
        for(int h:{360,720})for(const auto& cam:scene.cams){
            View v(cam,h*16/9,h);
            for(size_t i=0;i<scene.objs.size();++i){
                auto image=images->object[i];if(!image)continue;
                const auto& o=scene.objs[i];V c=v.local(o.center);
                if(!v.visible(c,o.radius)||!eligibleColor011(o,scene.fam[o.family],c,v))continue;
                auto [yaw,elev]=angles(o,v);bool repeat=(imageFlags[i]&1)!=0;
                auto key=colorKey011(o.family,image,repeat,yaw,elev);
                auto& item=candidates[key];
                if(!item.uses)item={key,o.family,image,repeat,yaw,elev,0};
                ++item.uses;
            }
        }
        std::vector<Candidate> ranked;for(const auto& item:candidates)ranked.push_back(item.second);
        std::sort(ranked.begin(),ranked.end(),[](const auto& a,const auto& b){return a.uses==b.uses?a.key<b.key:a.uses>b.uses;});
        if(ranked.size()>2048)ranked.resize(2048);
        auto dst=scene.root/"color011.nrc",tmp=scene.root/"color011.tmp";
        std::ofstream out(tmp,std::ios::binary);require(bool(out),"011 cannot write bank");
        auto le=[&](uint64_t x,unsigned n){for(unsigned i=0;i<n;++i)out.put(char((x>>(8*i))&255));};
        out.write("NC11",4);le(0,4);std::vector<std::pair<uint64_t,uint64_t>> checks;uint64_t samples=0;
        for(const auto& item:ranked){
            const auto& m=textureMesh011(item.family);const auto& uv=uv011(item.family,m.v.size());
            auto t=capture011(m,uv,*images,item.image,item.repeat,item.yaw,item.elev);
            uint32_t count=0;for(auto d:t.depth)count+=d!=0;if(!count)continue;
            le(item.key,8);le(count,4);
            for(unsigned k=0;k<4096;++k)if(t.depth[k]){le(k,2);le(t.depth[k],2);le(t.rgb[k],3);}
            checks.emplace_back(item.key,digest011(t));samples+=count;
        }
        out.seekp(4);le(checks.size(),4);out.close();require(bool(out),"011 bank write");
        {ColorBank011 verify(tmp);for(auto [k,h]:checks)require(digest011(verify.get(k))==h,"011 RGBD roundtrip");}
        require(!fs::exists(dst),"011 bank already exists");fs::rename(tmp,dst);
        std::cout<<"NRU011 candidates="<<candidates.size()<<" learned="<<checks.size()<<" samples="<<samples<<" bytes="<<fs::file_size(dst)<<'\n';
    }
    bool drawColor011(const Obj& o,const Family& f,V c,const View& v,bool forceExact){
        if(!colors||forceExact||!eligibleColor011(o,f,c,v))return false;
        auto [yaw,elev]=angles(o,v);
        auto key=colorKey011(o.family,images->object[objectId],(imageFlags[objectId]&1)!=0,yaw,elev);
        if(!colors->records.count(key))return false;
        V p=v.screen(c);double rad=v.f*o.radius/c.z*32/31,side=2*rad,l=p.x-rad,top=p.y-rad;
        if(side<=0)return false;
        int x0=int(std::clamp(std::floor(l),0.,double(v.w))),x1=int(std::clamp(std::ceil(l+side),0.,double(v.w)));
        int y0=int(std::clamp(std::floor(top),0.,double(v.h))),y1=int(std::clamp(std::ceil(top+side),0.,double(v.h)));
        if(frame.hidden(x0,y0,x1,y1,1/(c.z-o.radius))){++frame.st.hidden;return true;}
        bool hit=false;const auto& t=colorCache.get(key,[&](){return colors->get(key);},hit);
        ++frame.st.colorTiles;++frame.st.tiles;
        for(int y=y0;y<y1;++y){int ty=int((y+.5-top)*64/side);if(ty<0||ty>=64)continue;
            for(int x=x0;x<x1;++x){int tx=int((x+.5-l)*64/side);if(tx<0||tx>=64)continue;
                size_t k=size_t(ty)*64+tx;if(!t.depth[k])continue;
                double z=c.z-(double(t.depth[k])-32768)/32767*o.radius;
                if(z>=Near)frame.pixel(x,y,1/z,t.rgb[k],255,false);
            }
        }return true;
    }
