// Each draw covers a small part of the original patch so a 140 m frustum
// doesn't submit the other side of a 256 m tile. UVs and triangles are copied.
void tileGrid(Export& out,const mesh::RenderMesh& source,int cells,Surface surface,int edge){
 if(source.ranges.size()!=1||source.vertices.size()!=size_t(cells+1)*(cells+1))throw std::runtime_error("Unexpected terrain grid layout");
 for(int z=0;z<cells;z+=edge)for(int x=0;x<cells;x+=edge){
  mesh::RenderMesh chunk;int w=std::min(cells-x,edge),h=std::min(cells-z,edge);
  chunk.vertices.reserve(size_t(w+1)*(h+1));chunk.indices.reserve(size_t(w)*h*6);
  for(int row=0;row<=h;row++){
   auto first=source.vertices.begin()+size_t(z+row)*(cells+1)+x;chunk.vertices.insert(chunk.vertices.end(),first,first+w+1);
  }
  for(int row=0;row<h;row++)for(int col=0;col<w;col++){
   unsigned a=row*(w+1)+col,b=a+w+1;
   chunk.indices.insert(chunk.indices.end(),{a,b,a+1,a+1,b,b+1});
  }
  auto range=source.ranges.front();range.indexStart=0;range.indexCount=uint32_t(chunk.indices.size());chunk.ranges.push_back(std::move(range));
  out.fixed(std::move(chunk),surface);
 }
}
int surroundingTerrain(Export& out,const level::Level& level,const std::string& name){
 auto& fs=out.tex.fs;int x=0,z=0,size=0,bits=0,count=0;Vec3f scale{};
 con::Interpreter parser(fs,[&](const con::Command& c){
  if(c.lowerPath=="heightmapcluster.addheightmap"){x=c.argInt(1).value_or(0);z=c.argInt(2).value_or(0);size=bits=0;}
  else if(c.lowerPath=="heightmap.setsize")size=c.argInt(0).value_or(0);
  else if(c.lowerPath=="heightmap.setbitresolution")bits=c.argInt(0).value_or(0);
  else if(c.lowerPath=="heightmap.setscale"){if(auto v=c.argVec3(0))scale={v->x,v->y,v->z};}
  else if(c.lowerPath=="heightmap.loadheightdata"&&(x||z)){
   auto bytes=fs.read(c.argStr(0));if(bits!=8||size<2||!bytes||bytes->size()!=size_t(size)*size)throw std::runtime_error("Unexpected BF2 secondary terrain");
   const int cells=size-1;
   auto height=[&](int a,int b){return float(std::to_integer<unsigned char>((*bytes)[std::clamp(b,0,cells)*size+std::clamp(a,0,cells)]))*scale.y;};
   mesh::RenderMesh grid;grid.vertices.reserve(size_t(size)*size);
   for(int j=0;j<size;j++)for(int i=0;i<size;i++){
    mesh::Vertex v;v.position={(i+(x-.5f)*cells)*scale.x,height(i,j),(j+(z-.5f)*cells)*scale.z};
    auto n=normalize(Vec3f{height(i-1,j)-height(i+1,j),2*scale.x,height(i,j-1)-height(i,j+1)});v.normal={n.x,n.y,n.z};
    v.uv[0]=float(i)/cells;v.uv[1]=float(j)/cells;grid.vertices.push_back(v);
   }
   std::string suffix="_s"+std::to_string(count)+".dds";mesh::DrawRange range;
   range.maps={level.terrain.colormapBase+suffix,"",level.terrain.lowDetailmapBase+suffix};grid.ranges.push_back(std::move(range));
   tileGrid(out,grid,cells,FarTerrain,64);++count;
  }
 });
 if(!parser.runFile("levels/"+name+"/heightdata.con"))throw std::runtime_error("Cannot import terrain surroundings");
 return count;
}
