#include "src/m3d_dx11_shader_cache.h"
#include <QCoreApplication>
#include <QDir>
#include <QDebug>
#include <cstring>
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);
    if(argc!=2)return 1;
    const QByteArray mode(argv[1]);
    constexpr char source[]="float4 main():SV_Target {return float4(1,0,0,1);}";
    Microsoft::WRL::ComPtr<ID3DBlob> code,diag;
    const auto hr=m3d::dx11::compileCached(source,sizeof(source)-1,"cache_test",nullptr,nullptr,"main","ps_4_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,code.GetAddressOf(),diag.GetAddressOf());
    if(FAILED(hr)||!code||std::memcmp(code->GetBufferPointer(),"DXBC",4))return 2;
    const QDir root(m3d::dx11::disk_shader::userDirectory());
    const auto files=root.entryList({QStringLiteral("*.dxbcache")},QDir::Files);
    if(files.isEmpty())return 3;
    if(mode=="corrupt"){QFile f(root.filePath(files.front()));if(!f.open(QIODevice::WriteOnly|QIODevice::Truncate)||f.write("invalid")!=7)return 4;}
    return 0;
}
