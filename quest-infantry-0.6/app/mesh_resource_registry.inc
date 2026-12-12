// BF2 names render and collision resources independently of the object that uses them.
std::string_view Registry::renderMeshPath(std::string_view name) const {
  const auto found = renderMeshes_.find(toLower(name));
  return found == renderMeshes_.end() ? std::string_view{} : found->second;
}

std::string_view Registry::particleMeshPath(std::string_view name) const {
  const auto found = particleMeshes_.find(toLower(name));
  return found == particleMeshes_.end() ? std::string_view{} : found->second;
}

std::string_view Registry::collisionMeshPath(std::string_view name) const {
  const auto found = collisionMeshes_.find(toLower(name));
  return found == collisionMeshes_.end() ? std::string_view{} : found->second;
}

void Registry::recordMeshDeclaration(const con::Command& command) {
  if (command.path.size() != 2 || command.args.empty()) return;
  const auto family = toLower(command.path[0]);
  const auto method = toLower(command.path[1]);
  const auto directory = assetParentDir(command.file);
  if (family == "collisionmanager" && method == "createtemplate") {
    const auto name = toLower(command.args[0]);
    collisionMeshes_[name] = joinAssetPath(directory, "meshes/" + name + ".collisionmesh");
  } else if (family == "geometrytemplate" && method == "create" && command.args.size() >= 2) {
    const auto kind = toLower(command.args[0]);
    if (kind == "meshparticlemesh") {
      const auto name = toLower(command.args[1]);
      particleMeshes_[name] = joinAssetPath(directory, "meshes/" + name + ".bundledmesh");
      return;
    }
    if (kind != "staticmesh" && kind != "bundledmesh" && kind != "skinnedmesh") return;
    const auto name = toLower(command.args[1]);
    renderMeshes_[name] = joinAssetPath(directory, "meshes/" + name + "." + kind);
  }
}
