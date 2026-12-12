void exportVehiclePartSpans(std::vector<WingSpan>& spans,const game::Registry& registry,
                     const game::ObjectTemplate& root,const SpawnerModels& visual,const Export& e){
 std::set<int> movingParts;
 if(auto rig=loadDriverRig(registry,root.name)){
  if(rig->wheelPart>=0)movingParts.insert(rig->wheelPart);
  for(const auto& seat:rig->passengers){
   if(!seat.optics || !seat.optics->returningCamera)continue;
   for(const auto& mount:seat.optics->joints)if(mount.geometryPart>=0)movingParts.insert(mount.geometryPart);
  }
 }
 for(const auto& child:root.children){
  const auto* wing=registry.find(child.name);
  if(wing&&normalizeAssetPath(wing->className)=="wing"&&wing->property("setInputToPitch")){
   const auto part=wing->number("geometryPart");
   if(part&&*part>=0)movingParts.insert(int(*part));
  }
 }
 for(const auto& joint:loadJetGearJoints(registry,root))
  if(joint.geometryPart>=0)movingParts.insert(joint.geometryPart);
 if(movingParts.empty())return;
 std::set<int> models(visual.exterior.begin(),visual.exterior.end());
 if(visual.driver>=0)models.insert(visual.driver);
 for(const int id:models){
  const auto& model=e.models.at(id);
  const auto& mesh=model.geometry;
  if(mesh.vertexPart.empty())continue;
  for(size_t m=0;m<model.ranges.size();m++){
   const auto& material=model.ranges[m];const size_t first=spans.size();bool moving=false;
   for(uint32_t i=material.first;i<material.first+material.count;i+=3){
    const auto p=mesh.vertexPart.at(mesh.indices.at(i));
    int part=movingParts.contains(p)?int(p):-1;
    for(unsigned j=1;j<3;j++){
     const int other=mesh.vertexPart.at(mesh.indices.at(i+j));
     if((movingParts.contains(other)?other:-1)!=part)
      throw std::runtime_error(root.name+": vehicle triangle crosses a rigid attachment");
    }
    moving|=part>=0;
    if(spans.size()>first && spans.back().part==part)spans.back().count+=3;
    else spans.push_back({id,int(m),part,i,3});
   }
   if(!moving)spans.resize(first);
  }
 }
}
