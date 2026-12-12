// Included in Manager::animate by the isolated engine extension. The local
// simulation supplies ownership; the original map supplies positions/artwork.
// Preserve a selected control-point ID when the friendly marker list changes.
const int previousPoint = spawnScreen_.chosenPoint();
bool ownerChanged = false;
for (auto& point : controlPoints_) {
  const auto at = values_.find("QuestPointOwner" + std::to_string(point.id));
  if (at == values_.end()) continue;
  const float owner = at->second;
  if (owner != 0 && owner != 1 && owner != 2) continue;
  if (point.team != static_cast<int>(owner)) {
    point.team = static_cast<int>(owner);
    ownerChanged = true;
  }
}
if (ownerChanged) {
  context_.mapMarkers.clear();
  for (const auto& point : controlPoints_) {
    Context::MapMarker marker;
    marker.worldX = point.position.x;
    marker.worldZ = point.position.z;
    marker.label = point.nameKey;
    marker.texture = controlPointIcon(
        point.team == 0 || level_ == nullptr ? "" : level_->teamNames[point.team],
        point.unableToChangeTeam);
    context_.mapMarkers.push_back(std::move(marker));
  }
  context_.mapMarkers.insert(context_.mapMarkers.end(), assetMarkers_.begin(), assetMarkers_.end());
  dynamicContext_.mapMarkers = context_.mapMarkers;
  applySpawnState();
  const auto& points = spawnScreen_.markerPoints();
  const auto selected = std::find(points.begin(), points.end(), previousPoint);
  spawnScreen_.mutableChoice().marker = selected == points.end()
      ? -1 : static_cast<int>(selected - points.begin());
  applySpawnState();
  for (auto& live : dynamic_) {
    if (live.node->type == NodeType::Map || live.node->type == NodeType::MiniMap)
      live.built = false;
  }
  dirty_ = spawnDirty_ = true;
}
