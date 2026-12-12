# Route material information from the soldier's existing contact pass.
# Keep the original mesh-local indices for other engine consumers.
set(_contact_inc "${CMAKE_CURRENT_BINARY_DIR}/quest_engine_include/obf2/server")
file(MAKE_DIRECTORY "${_contact_inc}")
target_include_directories(obf2_server BEFORE PUBLIC
  "${CMAKE_CURRENT_BINARY_DIR}/quest_engine_include" "${CMAKE_CURRENT_LIST_DIR}/engine_support")

function(soldier_contact_edit var old replacement)
  string(FIND "${${var}}" "${old}" pos)
  if(pos LESS 0)
    message(FATAL_ERROR "Reference soldier contact layout changed in ${var}: ${old}")
  endif()
  string(REPLACE "${old}" "${replacement}" result "${${var}}")
  set(${var} "${result}" PARENT_SCOPE)
endfunction()

file(READ "${_server_dir}/include/obf2/server/physics.h" _contact_text)
soldier_contact_edit(_contact_text [=[#pragma once]=] [=[#pragma once
#include "obf2/server/soldier_audio_surface.h"]=])
soldier_contact_edit(_contact_text [=[  float sprintRechargeDelay = 0.0f;    // +0x5b4]=] [=[  float sprintRechargeDelay = 0.0f;    // +0x5b4
  SoldierAudioSurface lastAudioSurface;]=])
write_engine_source("quest_engine_include/obf2/server/physics.h" _contact_text)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_server_dir}/include/obf2/server/physics.h")

file(READ "${_server_dir}/include/obf2/server/collision_world.h" _contact_text)
soldier_contact_edit(_contact_text [=[  std::uint16_t material = 0;
};

// One collision layer]=] [=[  std::uint16_t material = 0;
  int surfaceMaterial = -1;
  bool staticSurface = false;
};

// One collision layer]=])
soldier_contact_edit(_contact_text [=[  Mat4 local = Mat4::identity();]=] [=[  Mat4 local = Mat4::identity();
  std::vector<int> surfaceMaterials;]=])
soldier_contact_edit(_contact_text [=[void addLayer(const mesh::CollisionLayer& layer, const Mat4& transform);]=] [=[void addLayer(const mesh::CollisionLayer& layer, const Mat4& transform,
                const std::vector<int>& surfaceMaterials = {});]=])
soldier_contact_edit(_contact_text [=[  std::uint32_t layers_ = 0;]=] [=[  std::uint32_t layers_ = 0;
  std::unordered_map<std::uint32_t,std::vector<int>> staticSurfaceMaterials_;]=])
write_engine_source("quest_engine_include/obf2/server/collision_world.h" _contact_text)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_server_dir}/include/obf2/server/collision_world.h")

file(READ "${_server_dir}/include/obf2/server/collision_objects.h" _contact_text)
soldier_contact_edit(_contact_text [=[std::vector<CollisionPiece>& out, int depth);]=] [=[const std::vector<int>& materials, std::vector<CollisionPiece>& out, int depth);]=])
write_engine_source("quest_engine_include/obf2/server/collision_objects.h" _contact_text)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_server_dir}/include/obf2/server/collision_objects.h")

function(soldier_contact_materials var)
  set(_contact_text "${${var}}")
soldier_contact_edit(_contact_text [=[int collisionPart(]=] [=[// mapMaterial <mesh index> <authored name> <global id>. A later .tweak overrides the .con.
std::vector<int> surfaceMaterials(const game::ObjectTemplate& owner) {
  std::vector<int> result;
  if (const auto* values = owner.propertyHistory("mapMaterial")) {
    for (const auto& entry : *values) {
      const auto index = entry.asInt(0), material = entry.asInt(2);
      if (!index || *index < 0 || *index > 65535 || !material) continue;
      if (result.size() <= static_cast<std::size_t>(*index)) result.resize(*index+1, -1);
      result[*index] = *material;
    }
  }
  return result;
}

int collisionPart(]=])
soldier_contact_edit(_contact_text [=[if (const auto* layer = mesh->validLayer]=] [=[const auto materials = surfaceMaterials(*root);
      if (const auto* layer = mesh->validLayer]=])
soldier_contact_edit(_contact_text [=[{layer, Mat4::identity()}]=] [=[{layer, Mat4::identity(), materials}]=])
soldier_contact_edit(_contact_text [=[*mesh, pieces, 1);]=] [=[*mesh, materials, pieces, 1);]=])
soldier_contact_edit(_contact_text [=[std::vector<CollisionPiece>& out, int depth) {]=] [=[const std::vector<int>& materials, std::vector<CollisionPiece>& out, int depth) {]=])
soldier_contact_edit(_contact_text [=[if (const auto* layer = own->validLayer]=] [=[const auto childMaterials = surfaceMaterials(*object);
      if (const auto* layer = own->validLayer]=])
soldier_contact_edit(_contact_text [=[out.push_back({layer, transform});
      }
      walkChildren]=] [=[out.push_back({layer, transform, childMaterials});
      }
      walkChildren]=])
soldier_contact_edit(_contact_text [=[*own, out, depth + 1);]=] [=[*own, childMaterials, out, depth + 1);]=])
soldier_contact_edit(_contact_text [=[out.push_back({layer, transform});]=] [=[out.push_back({layer, transform, materials});]=])
soldier_contact_edit(_contact_text [=[transform, mesh, out, depth + 1);]=] [=[transform, mesh, materials, out, depth + 1);]=])
soldier_contact_edit(_contact_text [=[world->addLayer(*piece.layer, transform * piece.local);]=] [=[world->addLayer(*piece.layer, transform * piece.local, piece.surfaceMaterials);]=])
  set(${var} "${_contact_text}" PARENT_SCOPE)
endfunction()

soldier_contact_edit(_collisions [=[for (PerObject& object : objects) {]=] [=[for (PerObject& object : objects) {
    const auto map = staticSurfaceMaterials_.find(object.object);]=])
soldier_contact_edit(_collisions [=[contact.material = tri->material;]=] [=[contact.material = tri->material;
      contact.staticSurface = map != staticSurfaceMaterials_.end();
      if (contact.staticSurface && tri->material < map->second.size())
        contact.surfaceMaterial = map->second[tri->material];]=])
soldier_contact_edit(_collisions [=[void CollisionWorld::addLayer(const mesh::CollisionLayer& layer, const Mat4& transform) {]=] [=[void CollisionWorld::addLayer(const mesh::CollisionLayer& layer, const Mat4& transform,
                              const std::vector<int>& materials) {]=])
soldier_contact_edit(_collisions [=[const std::uint32_t object = layers_++;]=] [=[const std::uint32_t object = layers_++;
  staticSurfaceMaterials_.emplace(object, materials);]=])
file(READ "${_server_dir}/src/soldier_node.cpp" _contact_text)
soldier_contact_edit(_contact_text [=[const bool feet = contact.point.y < feetBelow;]=] [=[body.lastAudioSurface.mesh(contact.point, contact.surfaceMaterial, contact.staticSurface, body.velocity);
    const bool feet = contact.point.y < feetBelow;]=])
soldier_contact_edit(_contact_text [=[    // The terrain's strength is]=] [=[    body.lastAudioSurface.terrain({point.x,ground.height,point.z}, body.velocity);
    // The terrain's strength is]=])
write_engine_source("quest_soldier_node.cpp" _contact_text)
list(REMOVE_ITEM _server_sources src/soldier_node.cpp)
list(APPEND _server_sources "${CMAKE_CURRENT_BINARY_DIR}/quest_soldier_node.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_server_dir}/src/soldier_node.cpp")
