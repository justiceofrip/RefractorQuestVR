# Keep the pinned reference checkout untouched. These narrow, checked edits
# extend its original HUD renderer in this build only.
function(write_engine_source filename variable)
  set(path "${CMAKE_CURRENT_BINARY_DIR}/${filename}")
  if(EXISTS "${path}")
    file(READ "${path}" previous)
    if(previous STREQUAL ${variable})
      return()
    endif()
  endif()
  file(WRITE "${path}" "${${variable}}")
endfunction()
# The retail AnimationValueHolder.values command stores min, max and reference
# speed from arguments 1, 3 and abs(2). The fixed source is also used by the
# soldier exporter, so visible and collision-pose clocks share these values.
if(TARGET obf2_anim)
  get_target_property(_anim_dir obf2_anim SOURCE_DIR)
  get_target_property(_anim_sources obf2_anim SOURCES)
  file(READ "${_anim_dir}/src/system.cpp" _anim_system)
  set(_anim_old [=[holder.high = command.argFloat(1).value_or(0.0f);
      holder.extra = command.argFloat(2).value_or(0.0f);]=])
  set(_anim_pc [=[holder.high = command.argFloat(2).value_or(0.0f);
      holder.extra = std::abs(command.argFloat(1).value_or(0.0f));]=])
  string(FIND "${_anim_system}" "${_anim_old}" _anim_at)
  if(_anim_at LESS 0)
    message(FATAL_ERROR "Reference animation range parser changed")
  endif()
  string(REPLACE "${_anim_old}" "${_anim_pc}" _anim_system "${_anim_system}")
  # Retail Bundle construction supplies these fades before the authored values.
  string(REPLACE "    Bundle bundle;" "    Bundle bundle;\n    bundle.fadeInTime = 0.2f;\n    bundle.fadeOutTime = 0.1f;" _anim_system "${_anim_system}")
  write_engine_source(quest_animation_system.cpp _anim_system)
  list(REMOVE_ITEM _anim_sources src/system.cpp)
  set_property(TARGET obf2_anim PROPERTY SOURCES "${_anim_sources};${CMAKE_CURRENT_BINARY_DIR}/quest_animation_system.cpp")
endif()
get_target_property(_hud_sources obf2_hud SOURCES)
# A BF2 object definition can include its own .tweak file. Replaying that
# file a second time as a registry root duplicates list entries such as
# addFireRate and addTemplate. Preserve explicit includes and unpaired files.
get_target_property(_session_dir obf2_session SOURCE_DIR)
get_target_property(_session_sources obf2_session SOURCES)
file(READ "${_session_dir}/src/remote_world.cpp" _registry_source)
set(_feed "      for (const obf2::con::Command& command : parsed[i]) registry.feed(command);")
string(FIND "${_registry_source}" "${_feed}" _feed_at)
if(_feed_at LESS 0)
  message(FATAL_ERROR "Reference registry loading changed")
endif()
string(PREPEND _registry_source "#include <unordered_set>\n")
string(REPLACE "  std::vector<std::string> configs;" "  std::unordered_set<std::string> includedTweaks;\n  std::vector<std::string> configs;" _registry_source "${_registry_source}")
# Level archives can also mount their objects directly at Objects/. The original
# root definitions own those scripts, including their tweaks.
string(REPLACE "  std::sort(configs.begin(), configs.end());" [=[
  std::unordered_set<std::string> mountedLevelObjects;
  for (const auto& path : configs) {
    if (!path.starts_with("levels/")) continue;
    const auto separator = path.find('/', 7);
    if (separator == std::string::npos) continue;
    const auto canonical = path.substr(separator + 1);
    if (canonical.starts_with("objects/") && files.exists(canonical)) {
      mountedLevelObjects.insert(path);
      mountedLevelObjects.insert(canonical);
    }
  }
  std::erase_if(configs, [&](const auto& path) {
    return path.starts_with("levels/") && mountedLevelObjects.contains(path);
  });
  std::sort(configs.begin(), configs.end());]=] _registry_source "${_registry_source}")
string(REPLACE "${_feed}" [=[
      const auto& path = configs[start + i];
      if (includedTweaks.contains(path)) continue;
      if (obf2::assetExtension(path) == "con") {
        const auto tweak = path.substr(0, path.size() - 3) + "tweak";
        if (std::any_of(parsed[i].begin(), parsed[i].end(), [&](const auto& cmd) { return cmd.file == tweak; }))
          includedTweaks.insert(tweak);
      }
      for (const auto& command : parsed[i]) {
        // Init.con and StaticObjects.con both run local vehicle definitions.
        // They are already loaded as Objects roots with their paired tweaks.
        if (!path.starts_with("objects/") && mountedLevelObjects.contains(command.file)) continue;
        registry.feed(command);
      }]=] _registry_source "${_registry_source}")
write_engine_source(quest_registry.cpp _registry_source)
list(REMOVE_ITEM _session_sources src/remote_world.cpp)
set_property(TARGET obf2_session PROPERTY SOURCES "${_session_sources};${CMAKE_CURRENT_BINARY_DIR}/quest_registry.cpp")
get_target_property(_hud_source_dir obf2_hud SOURCE_DIR)
target_include_directories(obf2_hud PRIVATE "${_hud_source_dir}/src")
file(READ "${_hud_source_dir}/src/manager.cpp" _hud_manager)
# The single-player screen and simulation must resolve the same authored spawn IDs.
string(REPLACE "level->name, \"gpm_cq\", 16" "level->name, \"sp1\", 16" _hud_manager "${_hud_manager}")
set(_spawn_roots "for (const char* root : {\"SpawnMenu\", \"MapSplit\", \"TopLayer\"})")
string(FIND "${_hud_manager}" "${_spawn_roots}" _spawn_at)
if(_spawn_at LESS 0)
  message(FATAL_ERROR "Original HUD spawn animation anchor changed")
endif()
string(REPLACE "${_spawn_roots}" "for (const char* root : {\"SpawnMenu\", \"MapSplit\", \"TopLayer\", \"SpawnInfo\"})" _hud_manager "${_hud_manager}")
set(_spawn_header "  if (hooks_.reportRects) hooks_.reportRects(\"SpawnMenu\", built);")
string(FIND "${_hud_manager}" "${_spawn_header}" _spawn_at)
if(_spawn_at LESS 0)
  message(FATAL_ERROR "Original HUD spawn geometry anchor changed")
endif()
string(REPLACE "${_spawn_header}" "  for (auto& piece : buildTree(tree_, \"SpawnInfo\", font_.font, font_.atlasPath, screen_, spawnContext_)) built.push_back(std::move(piece));\n${_spawn_header}" _hud_manager "${_hud_manager}")
set(_animate_anchor "  const float slice = seconds > 0.25f ? 0.25f : seconds;")
string(FIND "${_hud_manager}" "${_animate_anchor}" _animate_at)
if(_animate_at LESS 0)
  message(FATAL_ERROR "Original HUD option update anchor changed")
endif()
string(REPLACE "${_animate_anchor}" [=[
  // GeneralSettings.apply can arrive while the round is open. Its opacity
  // values must reach the original plates and corner animation immediately.
  for (const char* key : {"MenuBackgroundAlpha", "MenuMapAlpha", "MenuMapIconAlpha"}) {
    const auto value = values_.find(key);
    if (value != values_.end() && alpha_[key] != value->second) {
      alpha_[key] = value->second;
      dirty_ = spawnDirty_ = true;
    }
  }
  backgroundAlpha_ = alpha_["MenuBackgroundAlpha"];
  const float slice = seconds > 0.25f ? 0.25f : seconds;
]=] _hud_manager "${_hud_manager}")
string(REPLACE [=[for (auto& piece : buildTree(tree_, "SpawnInfo", font_.font, font_.atlasPath, screen_, spawnContext_))]=] [=[for (auto& ticket : buildTree(tree_, "TicketInfo", font_.font, font_.atlasPath, screen_, spawnContext_)) built.push_back(std::move(ticket));
  for (auto& piece : buildTree(tree_, "SpawnInfo", font_.font, font_.atlasPath, screen_, spawnContext_))]=] _hud_manager "${_hud_manager}")
file(READ "${CMAKE_CURRENT_LIST_DIR}/app/hud_owner_update.inc" _owner_update)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/app/hud_owner_update.inc")
string(REPLACE "${_animate_anchor}" "${_owner_update}\n${_animate_anchor}" _hud_manager "${_hud_manager}")
# The reference display guessed a vehicle at each authored spawner. Let the
# running round supply the objects that actually spawned, including later captures.
string(FIND "${_hud_manager}" "  // What stands on the map besides the flags." _assets_start)
string(FIND "${_hud_manager}" "  // The spawn screen's context is the general one" _assets_end)
if(_assets_start LESS 0 OR _assets_end LESS_EQUAL _assets_start)
  message(FATAL_ERROR "Original HUD asset collection changed")
endif()
string(SUBSTRING "${_hud_manager}" 0 ${_assets_start} _before_assets)
string(SUBSTRING "${_hud_manager}" ${_assets_end} -1 _after_assets)
set(_hud_manager "${_before_assets}${_after_assets}")
set(_hud_header_path "obf2/hud/manager.h")
file(READ "${_hud_source_dir}/include/${_hud_header_path}" _hud_header)
string(FIND "${_hud_header}" "  void applySpawnState();" _declare_assets)
if(_declare_assets LESS 0)
  message(FATAL_ERROR "Original HUD manager interface changed")
endif()
string(REPLACE "  void applySpawnState();" [=[  void applySpawnState();
  void updateMapAssets(const game::Registry& registry, const std::vector<level::StaticObject>& spawned);
  void updateCombatInfantry(std::vector<MapInfantry>& next);
  const std::vector<Context::MapMarker>& mapAssets() const { return assetMarkers_; }]=] _hud_header "${_hud_header}")
string(REPLACE "  std::vector<Context::MapMarker> assetMarkers_;" "  std::vector<Context::MapMarker> assetMarkers_;\n  std::vector<MapInfantry> combatInfantry_;" _hud_header "${_hud_header}")
string(REPLACE "    bool built = false;" "    bool built = false;\n    float shownMapHeading = 0.0f;\n    float shownMapZoom = 0.0f;" _hud_header "${_hud_header}")
write_engine_source("quest_engine_include/${_hud_header_path}" _hud_header)
set(_render_header_path "obf2/hud/render.h")
file(READ "${_hud_source_dir}/include/${_render_header_path}" _render_header)
string(REPLACE "struct Context {" [=[struct MapInfantry {
  float worldX, worldZ, heading;
  bool local;
  bool operator==(const MapInfantry&) const = default;
};

struct Context {]=] _render_header "${_render_header}")
string(REPLACE "#include <functional>" "#include <array>\n#include <functional>" _render_header "${_render_header}")
string(REPLACE "  bool live = false;" "  bool live = false;\n  std::array<float, 4> mapMaskTransform{};" _render_header "${_render_header}")
write_engine_source("quest_engine_include/${_render_header_path}" _render_header)
file(READ "${_hud_source_dir}/src/map_node.cpp" _map_node)
set(_zoom_target "approach(zoom_, static_cast<float>(zoomIndex_), dt, 0.001f, snapNow);")
string(FIND "${_hud_manager}" "map_.takeRects(node);" _initial_zoom_at)
string(FIND "${_map_node}" "${_zoom_target}" _zoom_at)
if(_initial_zoom_at LESS 0 OR _zoom_at LESS 0)
  message(FATAL_ERROR "Original map zoom implementation changed")
endif()
# BF2.exe initialises the index to 1. Its normal minimap table contains
# 0.5, 1.5 and 2.5. The commander table contains 0, 1 and 2 instead.
string(REPLACE "map_.takeRects(node);" "map_.setZoomIndex(1);\n      map_.takeRects(node);" _hud_manager "${_hud_manager}")
string(REPLACE "${_zoom_target}" "const float targetZoom = static_cast<float>(zoomIndex_) + (commanderMode_ ? 0.0f : 0.5f);\n  approach(zoom_, targetZoom, dt, 0.001f, snapNow);" _map_node "${_map_node}")
write_engine_source(quest_map_node.cpp _map_node)
list(REMOVE_ITEM _hud_sources src/map_node.cpp)
list(APPEND _hud_sources "${CMAKE_CURRENT_BINARY_DIR}/quest_map_node.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_hud_source_dir}/src/map_node.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_hud_source_dir}/include/${_render_header_path}")
target_include_directories(obf2_hud BEFORE PUBLIC "${CMAKE_CURRENT_BINARY_DIR}/quest_engine_include")
target_include_directories(obf2_hud PRIVATE "${CMAKE_CURRENT_LIST_DIR}/app")
string(PREPEND _hud_manager "#include \"combat_minimap.h\"\n")
file(READ "${CMAKE_CURRENT_LIST_DIR}/app/hud_map_assets.inc" _map_assets)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/app/hud_map_assets.inc" "${_hud_source_dir}/include/${_hud_header_path}" "${_hud_source_dir}/src/manager.cpp")
string(APPEND _hud_manager "\n${_map_assets}\n")
# Live geometry can outlast the temporary node used to apply text overrides.
set(_dynamic_build "  return buildNode(copy, font_.font, font_.atlasPath, screen_, single);")
string(FIND "${_hud_manager}" "${_dynamic_build}" _dynamic_at)
if(_dynamic_at LESS 0)
  message(FATAL_ERROR "Original HUD dynamic node builder changed")
endif()
set(_map_changed "return std::abs(context_.mapU0 - live.shownValue) > 0.0002f ||")
string(FIND "${_hud_manager}" "${_map_changed}" _map_changed_at)
if(_map_changed_at LESS 0)
  message(FATAL_ERROR "Original HUD map invalidation changed")
endif()
string(REPLACE "${_map_changed}" [=[return (node.mapView == MapView::Mini && (map_.zoom() != live.shownMapZoom ||
            std::abs(mapAngle_.angle() - live.shownMapHeading) > 0.005f)) ||
           std::abs(context_.mapU0 - live.shownValue) > 0.0002f ||]=] _hud_manager "${_hud_manager}")
string(REPLACE "${_dynamic_build}" [=[  live.shownMapHeading = mapAngle_.angle();
  live.shownMapZoom = map_.zoom();
  auto pieces = isMap && copy.mapView == MapView::Mini
      ? buildCombatMinimap(copy, font_.font, font_.atlasPath, screen_, single, spawnContext_, live.shownMapHeading, combatInfantry_)
      : buildNode(copy, font_.font, font_.atlasPath, screen_, single);
  for (auto& piece : pieces) piece.node = live.node;
  return pieces;]=] _hud_manager "${_hud_manager}")
write_engine_source(quest_hud_manager.cpp _hud_manager)
list(REMOVE_ITEM _hud_sources src/manager.cpp)
# The native script reuses SelectKit1InactiveLabel under different parents.
# A global name-keyed animator let the hidden selected row hide the unselected
# Sniper caption too. Scope animation state to the parent, like the HUD tree.
file(READ "${_hud_source_dir}/src/animation.cpp" _hud_animation)
string(FIND "${_hud_animation}" "entries_.try_emplace(node.name)" _animation_at)
if(_animation_at LESS 0)
  message(FATAL_ERROR "Original HUD animation key anchor changed")
endif()
string(REPLACE "node.name" "(node.group + \"/\" + node.name)" _hud_animation "${_hud_animation}")
write_engine_source(quest_hud_animation.cpp _hud_animation)
list(REMOVE_ITEM _hud_sources src/animation.cpp)
file(READ "${_hud_source_dir}/src/hud.cpp" _hud_builder)
set(_create_anchor "    if (!readRect(command, node, skip)) return;")
string(FIND "${_hud_builder}" "${_create_anchor}" _create_at)
if(_create_at LESS 0)
  message(FATAL_ERROR "Original HUD text creation anchor changed")
endif()
string(REPLACE "${_create_anchor}" [=[
    if (!readRect(command, node, skip)) return;
    // The original spawn script redeclares the same Sniper caption with the
    // same parent and rectangle, then updates its text/style. Reuse that node
    // so its earlier authored tint survives instead of adding a white copy.
    if (type == NodeType::Text) {
      for (std::size_t i = 0; i < nodes_.size(); ++i) {
        const Node& old = nodes_[i];
        if (old.type == type && old.name == node.name && old.group == node.group &&
            old.x == node.x && old.y == node.y && old.width == node.width && old.height == node.height) {
          activeIndex_ = static_cast<int>(i);
          return;
        }
      }
    }
]=] _hud_builder "${_hud_builder}")
write_engine_source(quest_hud_builder.cpp _hud_builder)
list(REMOVE_ITEM _hud_sources src/hud.cpp)
# The reference HUD infers ammunition controls from player presence. The
# standalone supplies these from the equipped weapon and its live inventory.
file(READ "${_hud_source_dir}/src/states.cpp" _hud_states)
foreach(_flag PrimaryAmmoShow PrimaryAmmoBarShow PrimaryClipsShow)
  set(_entry "  changed |= set(variables, \"${_flag}\", view.hasPlayer);")
  string(FIND "${_hud_states}" "${_entry}" _entry_at)
  if(_entry_at LESS 0)
    message(FATAL_ERROR "Reference weapon HUD state changed: ${_flag}")
  endif()
  string(REPLACE "${_entry}" "" _hud_states "${_hud_states}")
endforeach()
write_engine_source(quest_hud_states.cpp _hud_states)
list(REMOVE_ITEM _hud_sources src/states.cpp)
set_property(TARGET obf2_hud PROPERTY SOURCES "${_hud_sources};${CMAKE_CURRENT_BINARY_DIR}/quest_hud_manager.cpp;${CMAKE_CURRENT_BINARY_DIR}/quest_hud_animation.cpp;${CMAKE_CURRENT_BINARY_DIR}/quest_hud_builder.cpp;${CMAKE_CURRENT_BINARY_DIR}/quest_hud_states.cpp")

# The reference utility remaps indices before it knows whether any vertex
# was unused. The vertex buffer must follow that order even when all were used.
get_target_property(_mesh_sources obf2_mesh SOURCES)
get_target_property(_mesh_dir obf2_mesh SOURCE_DIR)
file(READ "${_mesh_dir}/src/bf2_mesh.cpp" _mesh_impl)
set(_early_return "if (next == mesh.vertices.size()) return;  // every vertex is used")
string(FIND "${_mesh_impl}" "${_early_return}" _at)
if(_at LESS 0)
  message(FATAL_ERROR "Original mesh compaction implementation changed")
endif()
string(REPLACE "${_early_return}" "" _mesh_impl "${_mesh_impl}")
write_engine_source(quest_bf2_mesh.cpp _mesh_impl)
list(REMOVE_ITEM _mesh_sources src/bf2_mesh.cpp)
set_property(TARGET obf2_mesh PROPERTY SOURCES "${_mesh_sources};${CMAKE_CURRENT_BINARY_DIR}/quest_bf2_mesh.cpp")

# The PC's collision vertices carry their own material IDs, independently of faces.
# The Vodnik body uses both light armour and rubber in a single collision layer.
set(_collision_header_path "obf2/mesh/collision.h")
file(READ "${_mesh_dir}/include/${_collision_header_path}" _collision_header)
set(_face_list "  std::vector<CollisionFace> faces;")
string(FIND "${_collision_header}" "${_face_list}" _faces_at)
file(READ "${_mesh_dir}/src/collision.cpp" _collision_mesh)
set(_skip_vertex_materials [=[  // We do not need the vertex materials yet, but they have to be skipped.
  reader.skip(static_cast<std::size_t>(vertexCount) * 2, "col.vertexMaterials");]=])
string(FIND "${_collision_mesh}" "${_skip_vertex_materials}" _material_at)
if(_faces_at LESS 0 OR _material_at LESS 0)
  message(FATAL_ERROR "Original collision vertex-material layout changed")
endif()
string(REPLACE "${_face_list}" "${_face_list}\n  std::vector<std::uint16_t> vertexMaterials;" _collision_header "${_collision_header}")
string(REPLACE "${_skip_vertex_materials}" [=[  layer.vertexMaterials.resize(vertexCount);
  for (auto& material : layer.vertexMaterials) material = reader.word("col.vertexMaterials");]=] _collision_mesh "${_collision_mesh}")
write_engine_source("quest_engine_include/${_collision_header_path}" _collision_header)
write_engine_source(quest_collision_mesh.cpp _collision_mesh)
get_target_property(_mesh_sources obf2_mesh SOURCES)
list(REMOVE_ITEM _mesh_sources src/collision.cpp)
set_property(TARGET obf2_mesh PROPERTY SOURCES "${_mesh_sources};${CMAKE_CURRENT_BINARY_DIR}/quest_collision_mesh.cpp")
target_include_directories(obf2_mesh BEFORE PUBLIC "${CMAKE_CURRENT_BINARY_DIR}/quest_engine_include")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${_mesh_dir}/include/${_collision_header_path}" "${_mesh_dir}/src/collision.cpp")

# A new round removes all active vehicles. Release their native collision
# buffers and retire trailing handles without invalidating the remaining ones.
get_target_property(_server_sources obf2_server SOURCES)
get_target_property(_server_dir obf2_server SOURCE_DIR)
file(READ "${_server_dir}/src/collision_world.cpp" _collisions)
set(_remove_movable "movables_[handle].alive = false;\n  movables_[handle].triangles.clear();")
string(FIND "${_collisions}" "${_remove_movable}" _at)
if(_at LESS 0)
  message(FATAL_ERROR "Native movable cleanup implementation changed")
endif()
string(REPLACE "${_remove_movable}" "movables_[handle] = Movable{};\n  while (!movables_.empty() && !movables_.back().alive) movables_.pop_back();" _collisions "${_collisions}")
include("${CMAKE_CURRENT_LIST_DIR}/engine_soldier_surfaces.cmake")
write_engine_source(quest_collision_world.cpp _collisions)
list(REMOVE_ITEM _server_sources src/collision_world.cpp)
set_property(TARGET obf2_server PROPERTY SOURCES "${_server_sources};${CMAKE_CURRENT_BINARY_DIR}/quest_collision_world.cpp")

include("${CMAKE_CURRENT_LIST_DIR}/engine_mesh_resources.cmake")
