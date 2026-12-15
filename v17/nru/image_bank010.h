// Read-only dictionary of genuine image albedo patches, compiled offline.
struct ImageBank010{
    struct Level{uint32_t size=0;std::vector<uint32_t> patches;};
    struct Image{std::array<Level,4> levels;};
    std::vector<std::array<uint32_t,64>> pixels;
    std::vector<Image> images;
    std::vector<uint32_t> object;
    explicit ImageBank010(const fs::path& path,size_t objects){
        Read r(path);r.magic("NRI0");auto no=r.u32(),ni=r.u32(),np=r.u32();
        require(no==objects&&ni<=256&&np<=1000000&&fs::file_size(path)<=256ull*1024*1024,"010 image counts");
        pixels.resize(np);
        for(auto& patch:pixels)for(auto& x:patch){x=r.u32();require(x<=0xffffff,"010 image RGB");}
        images.resize(ni);
        for(auto& image:images)for(size_t i=0;i<4;++i){
            auto& level=image.levels[i];level.size=r.u32();require(level.size==(512u>>i),"010 image mip");
            level.patches.resize(size_t(level.size/8)*(level.size/8));
            for(auto& id:level.patches){id=r.u32();require(id<np,"010 image patch id");}
        }
        object.resize(no);for(auto& i:object){i=r.u32();require(i<=ni,"010 image id");}
        require(r.in.peek()==EOF,"010 image trailing bytes");
    }
    uint32_t sample(uint32_t image,unsigned mip,double u,double v)const{
        const auto& l=images[image-1].levels[mip];
        unsigned x=unsigned(std::clamp(u,0.,1.)*(l.size-1)),y=unsigned(std::clamp(v,0.,1.)*(l.size-1));
        return pixels[l.patches[size_t(y/8)*(l.size/8)+x/8]][(y%8)*8+x%8];
    }
};
