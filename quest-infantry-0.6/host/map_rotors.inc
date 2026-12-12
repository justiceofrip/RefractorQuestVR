std::vector<std::pair<std::string,RotorModels>> exportRotors(FileSystem& files,const game::Registry& registry,
                                                             const std::string& key,Export& assets){
 std::vector<std::pair<std::string,RotorModels>> result;
 const auto tree=game::flattenObject(registry,key);
 if(!tree)return result;
 for(const auto& part:tree->parts){
  if(normalizeAssetPath(part.className)!="rotor")continue;
  const auto* rotor=registry.find(part.templateName);
  const auto path=game::resolveGeometryPath(files,part.file,part.geometryName,&registry);
  const auto data=files.read(path);
  std::string error;
  const auto mesh=data?mesh::load(*data,mesh::Kind::Bundled,&error):std::nullopt;
  if(!rotor||!mesh||mesh->geometries.size()!=2)throw std::runtime_error("Invalid original rotor: "+part.templateName);
  RotorModels spec;
  spec.local=part.transform;
  auto readNumber=[&](const char* property){
   const auto* value=rotor->property(property);
   const auto number=value?value->asFloat():std::nullopt;
   if(!number||!std::isfinite(*number))throw std::runtime_error(part.templateName+": missing "+property);
   return *number;
  };
  spec.axle=int(readNumber("rotationAxle"));
  spec.changeLodAt=readNumber("changeLodAt");spec.tolerance=readNumber("tolerance");
  spec.solidSpeed=readNumber("rotationSpeedMod");spec.blurSpeed=readNumber("rotationSpeedModBlur");
  const std::string engine=normalizeAssetPath(rotor->text("engineName"));
  const auto* drive=registry.find(engine);
  if(!drive || normalizeAssetPath(drive->text("setEngineType"))!="c_ethelicopter")
   throw std::runtime_error(part.templateName+": missing helicopter engine");
  auto rollSetting=[&](const char* name){
   const auto* value=drive->property(name);
   auto vector=value?value->asVec3():std::nullopt;
   if(!vector || vector->z<=0)throw std::runtime_error(engine+": invalid "+name);
   return vector->z;
  };
  spec.engineRollLimit=rollSetting("setMaxRotation");
  spec.engineRollAcceleration=rollSetting("setAcceleration");
  spec.engineTorque=drive->number("setTorque").value_or(0);
  spec.engineDifferential=drive->number("setDifferential").value_or(0);
  if(spec.engineTorque<=0 || spec.engineDifferential<=0)throw std::runtime_error(engine+": invalid rotor drive");
  for(size_t group=0;group<2;++group){
   auto& ids=spec.meshes[group];
   for(size_t lod=0;lod<ids.size();++lod){
    if(lod>=mesh->geometries[group].lods.size() && lod){ids[lod]=ids[lod-1];continue;}
    auto piece=mesh::extract(*mesh,group,lod,&error);
    if(!piece||(ids[lod]=assets.add(std::move(*piece),Static))<0)
     throw std::runtime_error(part.templateName+": missing rotor geometry "+std::to_string(group));
   }
  }
  result.emplace_back(engine,spec);
 }
 return result;
}
