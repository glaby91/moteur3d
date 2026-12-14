// Included inside n4 after Read, Tile and Baked. Offline dictionary and read-only compositor bank.
struct RowBank010 {
    std::vector<uint8_t> data;
    std::vector<std::pair<size_t,size_t>> rows;
    std::vector<std::array<uint32_t,64>> patterns;
    std::unordered_map<uint64_t,uint32_t> keys;
    explicit RowBank010(const fs::path& path){
        Read r(path);r.magic("NR10");
        auto nk=r.u32(),nt=r.u32(),nr=r.u32();
        require(nk>0&&nk<=200000&&nt>0&&nt<=nk&&nr>0&&uint64_t(nr)<=uint64_t(nt)*64,"010 bank counts");
        auto size=fs::file_size(path);
        require(size<=512ull*1024*1024&&size>=16ull+uint64_t(nt)*256+uint64_t(nk)*12+uint64_t(nr)*3,"010 bank size");
        rows.reserve(nr);
        for(uint32_t i=0;i<nr;++i){
            auto n=r.u16();require(n>0&&n<=nru10row::Bytes+1,"010 row bytes");
            size_t start=data.size();require(start+n<=size,"010 row payload");
            data.resize(start+n);r.in.read(reinterpret_cast<char*>(data.data()+start),std::streamsize(n));
            require(bool(r.in),"010 truncated row");rows.emplace_back(start,n);
        }
        patterns.resize(nt);
        for(auto& t:patterns)for(auto& id:t){id=r.u32();require(id<nr,"010 row id");}
        keys.reserve(nk);
        for(uint32_t i=0;i<nk;++i){auto k=r.u64();auto t=r.u32();require(t<nt&&keys.emplace(k,t).second,"010 key id");}
        require(r.in.peek()==EOF,"010 trailing bytes");
    }
    bool get(uint64_t key,Tile& t)const{
        auto i=keys.find(key);if(i==keys.end())return false;
        for(size_t y=0;y<64;++y){
            const auto [start,n]=rows[patterns[i->second][y]];
            std::vector<uint8_t> packed(data.begin()+start,data.begin()+start+n);
            auto raw=nru10row::decode(packed);
            for(size_t x=0;x<64;++x){auto j=y*64+x;t.a[j]=raw[3*x];t.d[j]=uint16_t(raw[3*x+1]|(unsigned(raw[3*x+2])<<8));}
        }
        return true;
    }
};
void compileMotifs010(const fs::path& source,const fs::path& dest){
    nru10row::selftest();
    Baked original(source);require(!original.offsets.empty(),"010 empty source");
    std::vector<uint64_t> keys;for(const auto& item:original.offsets)keys.push_back(item.first);
    std::sort(keys.begin(),keys.end());
    std::unordered_map<std::string,uint32_t> rowIds,tileIds;
    std::vector<std::string> rows;
    std::vector<std::array<uint32_t,64>> tiles;
    std::vector<uint32_t> mapping;mapping.reserve(keys.size());
    auto started=std::chrono::steady_clock::now();
    for(auto key:keys){
        Tile tile;require(original.get(key,tile),"010 missing source tile");std::array<uint32_t,64> ids{};
        for(size_t y=0;y<64;++y){
            nru10row::Raw raw{};
            for(size_t x=0;x<64;++x){size_t k=y*64+x;raw[3*x]=tile.a[k];raw[3*x+1]=uint8_t(tile.d[k]);raw[3*x+2]=uint8_t(tile.d[k]>>8);}
            auto encoded=nru10row::encode(raw);
            std::string pattern(reinterpret_cast<const char*>(encoded.data()),encoded.size());
            auto found=rowIds.find(pattern);
            if(found==rowIds.end()){
                uint32_t id=uint32_t(rows.size());rows.push_back(pattern);rowIds.emplace(std::move(pattern),id);ids[y]=id;
            }else ids[y]=found->second;
        }
        std::string signature(reinterpret_cast<const char*>(ids.data()),sizeof(ids));
        auto found=tileIds.find(signature);
        if(found==tileIds.end()){uint32_t id=uint32_t(tiles.size());tiles.push_back(ids);tileIds.emplace(std::move(signature),id);mapping.push_back(id);}
        else mapping.push_back(found->second);
    }
    rowIds.clear();rowIds.rehash(0);tileIds.clear();tileIds.rehash(0);
    fs::path tmp=dest.string()+".tmp";
    std::ofstream out(tmp,std::ios::binary);require(bool(out),"010 cannot write");
    auto le=[&](uint64_t x,unsigned n){for(unsigned i=0;i<n;++i)out.put(char((x>>(8*i))&255));};
    out.write("NR10",4);le(keys.size(),4);le(tiles.size(),4);le(rows.size(),4);
    for(const auto& row:rows){le(row.size(),2);out.write(row.data(),std::streamsize(row.size()));}
    for(const auto& tile:tiles)for(auto id:tile)le(id,4);
    for(size_t i=0;i<keys.size();++i){le(keys[i],8);le(mapping[i],4);}
    out.close();require(bool(out),"010 write failed");rows.clear();rows.shrink_to_fit();
    // Independently decode and compare every original alpha AND depth sample.
    RowBank010 verified(tmp);
    for(auto key:keys){Tile a,b;require(original.get(key,a)&&verified.get(key,b)&&a.a==b.a&&a.d==b.d,"010 dictionary roundtrip");}
    require(!fs::exists(dest),"010 destination exists");fs::rename(tmp,dest);
    std::cout<<"NRU010 dictionary verified keys="<<keys.size()<<" unique_tiles="<<tiles.size()<<" unique_rows="<<verified.rows.size()
        <<" original_bytes="<<fs::file_size(source)<<" dictionary_bytes="<<fs::file_size(dest)
        <<" seconds="<<std::chrono::duration<double>(std::chrono::steady_clock::now()-started).count()<<'\n';
}
