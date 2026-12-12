namespace obf2::hud {
void Manager::updateCombatInfantry(std::vector<MapInfantry>& next) {
  if (combatInfantry_ == next) return;
  combatInfantry_.swap(next);
  for (auto& live : dynamic_) {
    if (live.node->mapView == MapView::Mini &&
        (live.node->type == NodeType::Map || live.node->type == NodeType::MiniMap))
      live.built = false;
  }
}

void Manager::updateMapAssets(const game::Registry& registry,
                             const std::vector<level::StaticObject>& spawned) {
  assetMarkers_.clear();
  auto addMarker = [&](const level::StaticObject& object, bool allowVehicle) {
    const auto* type = registry.find(object.templateName);
    if (!type) return;
    auto icon = [&](const char* component, const char* property) -> std::string {
      const auto* part = type->component(component);
      if (!part) return {};
      const auto it = part->properties.find(property);
      if (it == part->properties.end() || it->second.empty()) return {};
      return std::string(it->second.back().value());
    };
    std::string path = icon("StrategicObject", "intacticon");
    float size = 19.0f;
    if (path.empty() && allowVehicle) {
      path = icon("VehicleHud", "minimapicon");
      size = 16.0f;
    }
    if (path.empty()) return;
    std::replace(path.begin(), path.end(), '\\', '/');
    assetMarkers_.push_back({object.position.x, object.position.z, std::move(path), {}, size});
  };
  for (const auto& object : spawned) addMarker(object, true);
  if (level_) {
    for (const auto& object : level_->objects) addMarker(object, false);
  }

  // Flags precede assets in the original map draw order.
  context_.mapMarkers.resize(controlPoints_.size());
  context_.mapMarkers.insert(context_.mapMarkers.end(), assetMarkers_.begin(), assetMarkers_.end());
  dynamicContext_.mapMarkers = context_.mapMarkers;
  applySpawnState();
  for (auto& live : dynamic_) {
    if (live.node->type == NodeType::Map || live.node->type == NodeType::MiniMap)
      live.built = false;
  }
  dirty_ = spawnDirty_ = true;
}
}  // namespace obf2::hud
