void addMeshEmitter(Export& out,const game::Registry& registry,const game::ObjectTemplate& object,const Mat4& matrix,float defaultAffection){
 const auto number=[&](const char* k){return object.number(k).value_or(0.f);};
 const auto vector=[&](const char* k){return readParticleVector(object,k,{});};
 const auto zero=[&](const char* k){return length(vector(k))==0;};
 const auto fixedOne=[&](const char* k){std::array<float,4> curve{0,0,0,1};readParticleCurve(object,k,curve);return curve==std::array<float,4>{0,0,0,1};};
 if(normalizeAssetPath(object.text("emitterType"))!="standard" || normalizeAssetPath(object.text("blendMode"))!="alphablend" ||
    normalizeAssetPath(object.text("lodDistance"))!="high" || number("directionalScale")<=0 || number("isStaticSystem")==0 || number("isLocalSystem")!=0 ||
    number("showInThirdPerson")==0 || number("forceToWaterSurface")!=0 || number("collisionEnable")!=0 ||
    number("windAffectionFactor")!=0 || number("emitDelay")!=0 || number("emitTime")!=0 || number("preWarmTime")!=0 ||
    number("writeZ")!=0 || normalizeAssetPath(object.text("drawOrder"))!="back" ||
    number("randomIntensity")!=0 || !zero("rotationSpeed") || !zero("randomRotationSpeed") || !zero("randomRotation") ||
    !zero("emitRadius") || !zero("randomDirectionAngle") ||
    !fixedOne("gravityGraph") || !fixedOne("airResistanceGraph"))return;
 auto e=readEmitter(object,matrix);
 if(e.life<=0 || e.frequency<=0)return;
 const auto path=std::string(registry.particleMeshPath(object.text("geometry")));
 if(path.empty())throw std::runtime_error("Missing authored particle mesh "+std::string(object.text("geometry")));
 auto existing=out.particleMeshPaths.find(path);
 if(existing==out.particleMeshPaths.end()){
  const auto bytes=out.tex.fs.read(path);std::string error;
  if(!bytes)throw std::runtime_error("Unreadable particle mesh "+path);
  const auto raw=mesh::load(*bytes,mesh::Kind::Bundled,&error);
  if(!raw)throw std::runtime_error(path+": "+error);
  const auto render=mesh::extract(*raw,0,0,&error);
  if(!render || render->ranges.size()!=1 || render->ranges.front().maps.empty() || render->vertexPart.size()!=render->vertices.size())
   throw std::runtime_error("Particle mesh has no original batched diffuse geometry: "+path);
  const auto& range=render->ranges.front();
  const int texture=out.tex.get(range.maps.front());
  if(texture<0)throw std::runtime_error("Missing particle diffuse image "+range.maps.front());
  ParticleMeshSurface geometry;std::map<unsigned,unsigned> remap;
  for(size_t i=range.indexStart;i<range.indexStart+range.indexCount;i+=3){
   const auto first=render->indices.at(i);
   const auto part=render->vertexPart.at(first);
   for(unsigned j=0;j<3;++j){
    const auto idx=render->indices.at(i+j);
    if(render->vertexPart.at(idx)!=part)throw std::runtime_error("Cross-instance mesh particle triangle: "+path);
    if(part!=0)continue;
    const auto& v=render->vertices.at(idx);
    auto [it,added]=remap.emplace(idx,unsigned(geometry.vertices.size()));
    if(added)geometry.vertices.push_back({{v.position.x,v.position.y,v.position.z},v.uv[0],v.uv[1]});
    geometry.indices.push_back(it->second);
   }
  }
  if(geometry.indices.empty())throw std::runtime_error("Empty particle batch: "+path);
  existing=out.particleMeshPaths.emplace(path,std::make_pair(int(out.particleGeometry.size()),texture)).first;
  out.particleGeometry.push_back(std::move(geometry));
 }
 e.texture=existing->second.second;
 out.meshLayers.push_back({e,{object.number("lightAffectionFactor").value_or(defaultAffection),number("lightMapIntensityOffset")},
                           number("directionalScale"),number("alphaCull"),existing->second.first});
}

void addEmitters(Export& out,const game::Registry& registry,std::string_view name,const Mat4& matrix,std::vector<Emitter>& emitters,std::vector<ParticleLayerLighting>& lighting,std::vector<StationaryPlane>& planes,float defaultAffection,int depth=0){
 const auto* object=registry.find(name);
 if(!object||depth>12)return;
 if(normalizeAssetPath(object->className)=="meshparticlesystem"){addMeshEmitter(out,registry,*object,matrix,defaultAffection);return;}
 if(normalizeAssetPath(object->className)=="spriteparticlesystem" && !object->text("textureName").empty()){
  Emitter e=readEmitter(*object,matrix);e.texture=out.tex.get(std::string(object->text("textureName")));if(e.texture<0)return;
  if(e.frequency>0&&e.life>0){
   if(object->text("emitterType")=="Box"){
    if(const auto ranges=readEmitterRanges(*object)){
     PlacedBoxEmitter box;box.emitter=int32_t(emitters.size());box.ranges=*ranges;
     for(size_t axis=0;axis<3;++axis)box.basis[axis]={matrix.m[4*axis],matrix.m[4*axis+1],matrix.m[4*axis+2]};
     out.boxes.push_back(box);
    }
   }else if(normalizeAssetPath(object->text("emitterType"))=="standard" && length(e.radius)>0 &&
            object->number("isLocalSystem").value_or(0.f)==0){
    PlacedStandardEmitter standard;standard.emitter=int32_t(emitters.size());
    for(size_t axis=0;axis<3;++axis)standard.basis[axis]={matrix.m[4*axis],matrix.m[4*axis+1],matrix.m[4*axis+2]};
    out.standards.push_back(standard);
    StandardSpriteForces forces;
    readParticleCurve(*object,"gravityGraph",forces.gravityCurve);
    readParticleCurve(*object,"airResistanceGraph",forces.resistanceCurve);
    forces.windAffection=object->number("windAffectionFactor").value_or(0);
    out.standardForces.push_back(forces);
    out.standardDirections.push_back({readParticleVector(*object,"emitDirection",{0,1,0}),
                                      readParticleVector(*object,"randomDirectionAngle",{})});
   }
   emitters.push_back(e);
   lighting.push_back({object->number("lightAffectionFactor").value_or(defaultAffection),
                       object->number("lightMapIntensityOffset").value_or(0.f)});
  }
  return;
 }
 if(normalizeAssetPath(object->className)=="nonscreenalignedparticlesystem"){
  const auto shape=readEmitterShape(*object);
  const auto number=[&](const char* key){return object->number(key).value_or(0.f);};
  // The native stationary radial path needs neither collision nor a live water query.
  // Other planar systems can move, attach to an actor or snap to an animated water surface.
  if(!shape || shape->mode==RadialEmitter::Mode::Standard || number("emitSpeed")!=0 ||
     number("randomSpeed")!=0 || number("gravity")!=0 || number("windAffectionFactor")!=0 ||
     number("collisionEnable")!=0 || number("forceToWaterSurface")!=0 || number("isLocalSystem")!=0 ||
     number("alignRotationToSpeed")!=0 || number("emitDelay")!=0 || number("emitTime")!=0 ||
     number("animationEnable")!=0 || object->number("showInThirdPerson").value_or(1)==0)return;
  StationaryPlane plane;
  plane.particle=readEmitter(*object,matrix);
  if(plane.particle.frequency<=0 || plane.particle.life<=0)return;
  plane.particle.texture=out.tex.get(std::string(object->text("textureName")));
  if(plane.particle.texture<0)throw std::runtime_error("Missing native planar particle texture");
  // Read the rotation columns directly. Subtracting a large world-space origin
  // from two transformed points reduces precision at the outer edge of the map.
  for(int axis=0;axis<3;++axis)
   plane.basis[axis]={matrix.m[4*axis],matrix.m[4*axis+1],matrix.m[4*axis+2]};
  plane.light={object->number("lightAffectionFactor").value_or(defaultAffection),number("lightMapIntensityOffset")};
  plane.radial=*shape;
  readParticleCurve(*object,"rotationGraph",plane.rotationCurve);
  plane.randomSpin=number("randomRotationSpeed");
  plane.prewarm=number("preWarmTime");
  planes.push_back(plane);
  return;
 }
 std::set<std::tuple<std::string,float,float,float,float,float,float>> uniqueChildren;
 for(const auto& child:object->children){
  auto p0=child.position,r0=child.rotation;
  // The host registry also reads included tweaks directly. Repeated identical
  // attachment commands refer to the same emitter in the loaded BF2 bundle.
  if(!uniqueChildren.emplace(child.name,p0.x,p0.y,p0.z,r0.x,r0.y,r0.z).second)continue;
  auto p=child.position,r=child.rotation;
  addEmitters(out,registry,child.name,matrix*translation({p.x,p.y,p.z})*rotationYawPitchRoll(r.x,r.y,r.z),emitters,lighting,planes,defaultAffection,depth+1);
 }
}
