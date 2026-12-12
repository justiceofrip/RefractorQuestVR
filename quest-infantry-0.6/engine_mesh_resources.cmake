# BF2 registers mesh names in the file that declares the resource. An object in
# another directory can refer to either the render mesh or the collision mesh.
function(mesh_resource_replace source anchor replacement)
  string(FIND "${${source}}" "${anchor}" at)
  if(at LESS 0)
    message(FATAL_ERROR "Pinned mesh resource source changed at ${anchor}")
  endif()
  string(REPLACE "${anchor}" "${replacement}" result "${${source}}")
  set(${source} "${result}" PARENT_SCOPE)
endfunction()

function(replace_mesh_source target original generated variable)
  write_engine_source("${generated}" ${variable})
  get_target_property(sources ${target} SOURCES)
  list(REMOVE_ITEM sources "${original}")
  set_property(TARGET ${target} PROPERTY SOURCES "${sources};${CMAKE_CURRENT_BINARY_DIR}/${generated}")
endfunction()

get_target_property(_game_dir obf2_game SOURCE_DIR)
get_target_property(_srv_dir obf2_server SOURCE_DIR)
set(_header "obf2/game/object_template.h")
file(READ "${_game_dir}/include/${_header}" _registry)
mesh_resource_replace(_registry "  void feed(const con::Command& command);" [=[  void feed(const con::Command& command);
  std::string_view renderMeshPath(std::string_view name) const;
  std::string_view particleMeshPath(std::string_view name) const;
  std::string_view collisionMeshPath(std::string_view name) const;]=])
mesh_resource_replace(_registry "  Stats stats_;" [=[  Stats stats_;
  void recordMeshDeclaration(const con::Command& command);
  std::unordered_map<std::string, std::string> renderMeshes_, collisionMeshes_, particleMeshes_;]=])
write_engine_source("quest_engine_include/${_header}" _registry)
file(READ "${_game_dir}/src/object_template.cpp" _registry)
string(PREPEND _registry "#include \"obf2/core/path.h\"\n")
file(READ "${CMAKE_CURRENT_LIST_DIR}/app/mesh_resource_registry.inc" _declarations)
mesh_resource_replace(_registry "void Registry::feed(" "${_declarations}\nvoid Registry::feed(")
mesh_resource_replace(_registry [=[  if (toLower(command.path.front()) != "objecttemplate") return;]=] [=[  if (toLower(command.path.front()) != "objecttemplate") {
    recordMeshDeclaration(command);
    return;
  }]=])
replace_mesh_source(obf2_game "src/object_template.cpp" "quest_object_template.cpp" _registry)

set(_mesh_header "obf2/game/object_mesh.h")
file(READ "${_game_dir}/include/${_mesh_header}" _iface)
mesh_resource_replace(_iface "const std::string& geometryName);" "const std::string& geometryName, const Registry* registry = nullptr);")
write_engine_source("quest_engine_include/${_mesh_header}" _iface)
file(READ "${_game_dir}/src/object_mesh.cpp" _impl)
mesh_resource_replace(_impl "const std::string& geometryName) {" [=[const std::string& geometryName, const Registry* registry) {
  if (registry) {
    const auto resource = registry->renderMeshPath(geometryName);
    if (!resource.empty() && files.exists(resource)) return std::string(resource);
  }]=])
mesh_resource_replace(_impl "files, part.file, part.geometryName);" "files, part.file, part.geometryName, &registry);")
mesh_resource_replace(_impl "files, root->file, instance->geometryName);" "files, root->file, instance->geometryName, &registry);")
replace_mesh_source(obf2_game "src/object_mesh.cpp" "quest_object_mesh.cpp" _impl)
target_include_directories(obf2_game BEFORE PUBLIC "${CMAKE_CURRENT_BINARY_DIR}/quest_engine_include")

file(READ "${_srv_dir}/src/collision_objects.cpp" _collision)
mesh_resource_replace(_collision [=[  for (const char* subdirectory : {"meshes/", ""}) {
    const std::string path =
        joinAssetPath(dir, std::string(subdirectory) + std::string(name) + ".collisionmesh");]=] [=[  const std::string filename = std::string(name) + ".collisionmesh";
  for (const std::string& path : {std::string(registry_.collisionMeshPath(name)),
                                  joinAssetPath(dir, "meshes/" + filename),
                                  joinAssetPath(dir, filename)}) {
    if (path.empty()) continue;]=])
soldier_contact_materials(_collision)
replace_mesh_source(obf2_server "src/collision_objects.cpp" "quest_collision_objects.cpp" _collision)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${_game_dir}/include/${_header}" "${_game_dir}/include/${_mesh_header}"
  "${_game_dir}/src/object_mesh.cpp" "${_game_dir}/src/object_template.cpp"
  "${_srv_dir}/src/collision_objects.cpp" "${CMAKE_CURRENT_LIST_DIR}/app/mesh_resource_registry.inc")
