/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#pragma once

#include <AzCore/Asset/AssetCommon.h>
#include <AzCore/Component/EntityId.h>
#include <AzCore/base.h>
#include <AzCore/std/containers/unordered_map.h>
#include <AzCore/std/containers/unordered_set.h>
#include <AzCore/std/string/string.h>
#include <AzCore/std/containers/vector.h>

#include <IsaacLabBridge/LatencyStats.h>
#include <IsaacLabBridge/Protocol.h>

namespace IsaacLabBridge
{
    //! Mesh table key of the placeholder box a mapping version 1 object renders as.
    inline constexpr const char* BoxMeshAssetId = "isaaclabbridge/placeholder_box";
    //! Product path of the engine's 1x1x1 placeholder box (PrimitiveAssets gem) as built into
    //! the project asset cache.
    inline constexpr const char* BoxModelProductPath = "objects/_primitives/_box_1x1.fbx.azmodel";

    //! Atom StandardPBR values for one material slot of one visual, resolved on the Python
    //! side (base color already premultiplied with the OmniPBR tint). Unauthored values stay
    //! unset so the slot keeps the model's own default for them.
    struct MaterialOverrideSpec
    {
        AZStd::string slot; //!< glTF material slot name: "mesh" or "subset:<GeomSubset name>".
        bool hasBaseColor = false;
        float baseColor[3] = { 1.0f, 1.0f, 1.0f }; //!< Linear RGB in [0, 1] (baseColor.color).
        bool hasRoughness = false;
        float roughness = 1.0f; //!< roughness.factor.
        bool hasMetallic = false;
        float metallic = 0.0f; //!< metallic.factor.
        bool hasBaseColorTexture = false;
        AZStd::string baseColorTexture; //!< Authored mapping path; bound in NativeHost ApplyMappedMaterials.
        bool hasRoughnessTexture = false;
        AZStd::string roughnessTexture; //!< Authored mapping path; bound in NativeHost ApplyMappedMaterials.
        bool hasUvScale = false;
        float uvScale[2] = { 1.0f, 1.0f }; //!< Mapping uv_scale [U, V] -> Atom uv.tileU / uv.tileV.
    };

    //! One render mesh of an object: a shared model product placed relative to its owner.
    //! The transform is T * R * S - per-axis (non-uniform) scale is allowed, shear is not
    //! (Python rejects it). Objects carry it relative to the state-driven link entity,
    //! statics in world space.
    struct VisualSpec
    {
        AZStd::string meshAssetId; //!< Key into SceneLoadRequest::meshAssets (shared geometry).
        float position[3] = { 0.0f, 0.0f, 0.0f };
        float rotationXyzw[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
        float scale[3] = { 1.0f, 1.0f, 1.0f }; //!< Per-axis scale, applied through NonUniformScale.
        AZStd::vector<MaterialOverrideSpec> materials; //!< Per-slot overrides; empty = model defaults.
    };

    //! One load_scene "mesh_assets" entry: a content-hashed geometry, named once however many
    //! visuals reference it. Mapping version 1 has no table; its boxes use BoxMeshAssetId.
    struct MeshAssetSpec
    {
        AZStd::string meshAssetId;
        AZStd::string o3deProduct; //!< AssetProcessor product path, e.g. "assets/.../x.glb.azmodel".
        AZStd::vector<AZStd::string> materialSlots; //!< glTF material slot names, primitive order.
    };

    //! One entry of the load_scene "objects" or "statics" arrays, exactly as the Python side
    //! pre-resolved it: the ids arrive pre-assigned, so the bridge performs no name sorting
    //! and no id assignment of its own - it consumes ids exactly as given, and the same ids
    //! are the ones every state frame carries.
    //!
    //! Both mapping versions end up as visuals: version 2 sends them, and a version 1 box
    //! becomes one visual of the placeholder box product scaled to its size (statics placed
    //! at their position), so the mapper has a single spawn path.
    struct SceneObjectSpec
    {
        AZStd::string name; //!< Canonical object name.
        AZStd::string kind; //!< "robot-link" or "dynamic" for objects; carried for diagnostics.
        AZ::s32 id = 0; //!< Final object id; statics are never state-driven and keep 0.
        bool isStatic = false; //!< True for load_scene "statics" entries (spawn-once, placed by their visuals).
        AZStd::vector<VisualSpec> visuals; //!< Render meshes; objects: link-relative, statics: world.
    };

    //! The load_scene "shm" block: where the shared-memory state channel lives.
    struct StateChannelSpec
    {
        AZStd::string path; //!< Path of the backing file the Python channel memory-maps.
        AZ::u32 headerBytes = sizeof(Protocol::ShmFileHeader); //!< File header size (32 on the wire).
        AZ::u32 slotCount = 2; //!< Slot count (2: double buffered).
        AZ::u32 slotBytes = 0; //!< Payload capacity of one slot.
    };

    //! A complete, parsed load_scene payload: the pre-resolved scene table plus the state
    //! channel it publishes through. Parsed on the listener thread, consumed on the main thread.
    struct SceneLoadRequest
    {
        AZStd::string sceneId; //!< Scene identifier, diagnostics only.
        AZ::s32 mappingVersion = 1; //!< Scene mapping version the payload follows (1 = boxes, 2 = meshes).
        AZStd::vector<MeshAssetSpec> meshAssets; //!< Shared geometry table the visuals reference.
        AZStd::vector<SceneObjectSpec> objects; //!< State-driven objects, one per frame record.
        AZStd::vector<SceneObjectSpec> statics; //!< Spawn-once objects, placed by their world-space visuals.
        StateChannelSpec stateChannel; //!< The shared-memory channel the frames arrive on.
    };

    //! Spawns the entities a load_scene message describes and applies per-frame state to them.
    //!
    //! Thread model: every method is main thread only (the engine requires entity
    //! create/activate on the main thread). The listener thread parses control messages into
    //! a SceneLoadRequest; the system component's OnTick hands it here.
    //!
    //! Entities are created, activated, and destroyed through the game entity context
    //! (AzFramework::GameEntityContextRequestBus), never as bare AZ::Entity instances:
    //! only entities owned by that context resolve the owning-context -> Main scene ->
    //! RPI::Scene chain that MeshComponentController::Activate needs to reach the
    //! MeshFeatureProcessor, so they actually render. The context owns the entity lifetime;
    //! this class tracks ids only.
    //!
    //! Entity layout: every object is one "owner" entity (Transform only) that the state
    //! frames drive with the link's world pose, plus one child entity per visual (Transform +
    //! NonUniformScale + Mesh, and Material when the visual overrides slots) at the visual's
    //! local transform. Per-axis scale lives on the child's NonUniformScale component because
    //! AZ::Transform carries a uniform scale only. Statics use the same layout with an
    //! identity owner. Each mesh product is resolved to an AssetId once per load and shared by
    //! every visual that references it.
    //!
    //! Material overrides need the model's slot ids, which exist only once the model asset has
    //! loaded, so they are queued at spawn and applied by Tick() when the slots appear.
    //!
    //! Repeated load_scene calls rebuild from scratch: Clear() hands every previous entity
    //! back to the context (deactivated immediately, destroyed on the next engine tick)
    //! before the new scene spawns.
    class RobotStateMapper final
    {
    public:
        RobotStateMapper() = default;
        ~RobotStateMapper();

        RobotStateMapper(const RobotStateMapper&) = delete;
        RobotStateMapper& operator=(const RobotStateMapper&) = delete;

        //! Destroys any previous scene, then spawns every object and static with its visuals
        //! and registers the objects by id for Apply. Each mesh product is resolved once per
        //! load; a product missing from the catalog logs one error and its visuals still spawn
        //! (invisible but pose-correct).
        void LoadScene(const SceneLoadRequest& request);

        //! Main-thread housekeeping once per engine tick: applies queued material overrides to
        //! visuals whose model has finished loading, and gives up (one warning) on slow ones.
        void Tick();

        //! Applies one decoded state frame: per record, looks the object up by id and sets its
        //! world transform (position and xyzw quaternion pass through unchanged), and shows or
        //! hides all of its visuals' meshes to follow the record's ObjectFlagVisible bit. Unknown ids log one
        //! warning per id per scene and are otherwise ignored - never a rebuild. A non-zero
        //! publishTimeMs feeds the publish-to-apply latency statistics the periodic liveness
        //! line reports.
        void Apply(const Protocol::ObjectStateRecord* records, size_t recordCount, AZ::u64 sequence, double simTime,
            AZ::u32 publishTimeMs = 0);

        //! Destroys every spawned entity and clears all mappings. Idempotent.
        void Clear();

        bool HasScene() const
        {
            return !m_entities.empty();
        }

    private:
        //! Creates and activates one entity through the game entity context with a transform
        //! and, when withMesh, NonUniformScale + Mesh (+ Material when withMaterial).
        AZ::EntityId CreateEntity(const AZStd::string& name, bool withMesh, bool withMaterial);

        //! Spawns the owner entity of an object or static plus one child entity per visual,
        //! records every entity for Clear, and returns the owner (invalid on failure).
        AZ::EntityId SpawnObject(const SceneObjectSpec& spec, AZStd::vector<AZ::EntityId>& outMeshEntities);

        //! Resolves every mesh_assets product to a model AssetId, once per product.
        void ResolveMeshAssets(const SceneLoadRequest& request);

        //! Tries to apply one queued override set; false while the model's slots are not known yet.
        bool TryApplyMaterials(const AZ::EntityId& entityId, const AZStd::string& entityName,
            const AZStd::vector<MaterialOverrideSpec>& overrides) const;

        struct SpawnedEntity
        {
            AZ::EntityId m_entityId; //!< Entity owned by the game entity context; invalid when spawning failed.
            AZ::s32 m_objectId = 0; //!< Object id; 0 for statics (informational only).
        };

        struct MappedObject
        {
            AZ::EntityId m_entityId; //!< The owner entity this id drives; invalid when spawning failed.
            AZStd::vector<AZ::EntityId> m_meshEntities; //!< Visual children whose visibility follows the record.
            bool m_visible = true; //!< Mesh visibility last applied (entities spawn visible).
        };

        struct PendingMaterials
        {
            AZ::EntityId m_entityId; //!< Visual entity the overrides belong to.
            AZStd::string m_entityName; //!< For diagnostics.
            AZStd::vector<MaterialOverrideSpec> m_overrides;
            AZ::u64 m_deadlineMs = 0; //!< Wall clock after which the overrides are abandoned.
        };

        AZStd::vector<SpawnedEntity> m_entities; //!< Every spawned entity, in spawn order.
        AZStd::unordered_map<AZ::s32, MappedObject> m_objectsById; //!< State-driven objects by id.
        AZStd::unordered_map<AZStd::string, AZ::Data::AssetId> m_modelAssetIds; //!< mesh_asset_id -> model (shared).
        AZStd::vector<PendingMaterials> m_pendingMaterials; //!< Overrides waiting for their model's slots.
        AZStd::unordered_set<AZ::s32> m_warnedUnknownIds; //!< Anti-spam: one unknown-id warning per id.
        AZ::u64 m_appliedFrames = 0; //!< Total frames applied since the last LoadScene (liveness log).

        //! Publish-to-apply latency of the stamped frames applied since the last liveness line
        //! (and since the last Clear / LoadScene).
        LatencyStats m_latency;
    };
} // namespace IsaacLabBridge
