/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#pragma once

#include <AzCore/Asset/AssetCommon.h>
#include <AzCore/base.h>
#include <AzCore/std/containers/unordered_map.h>
#include <AzCore/std/containers/unordered_set.h>
#include <AzCore/std/smart_ptr/unique_ptr.h>
#include <AzCore/std/string/string.h>
#include <AzCore/std/containers/vector.h>

#include <IsaacLabBridge/Protocol.h>

namespace AZ
{
    class Entity;
}

namespace IsaacLabBridge
{
    //! One entry of the load_scene "objects" or "statics" arrays, exactly as the Python side
    //! pre-resolved it: the ids arrive pre-assigned, so the bridge performs no name sorting
    //! and no id assignment of its own - it consumes ids exactly as given, and the same ids
    //! are the ones every state frame carries.
    struct SceneObjectSpec
    {
        AZStd::string name; //!< Canonical object name.
        AZStd::string kind; //!< "robot-link" or "dynamic" for objects; carried for diagnostics.
        AZStd::string shape; //!< "box" today: every shape spawns the 1x1x1 placeholder box.
        AZ::s32 id = 0; //!< Final object id; statics are never state-driven and keep 0.
        bool isStatic = false; //!< True for load_scene "statics" entries (spawn-once, placed from `position`).
        float size[3] = { 1.0f, 1.0f, 1.0f }; //!< Extent in meters, per axis.
        float color[3] = { 0.8f, 0.8f, 0.8f }; //!< Linear color; carried but not applied yet (material TODO).
        float position[3] = { 0.0f, 0.0f, 0.0f }; //!< Statics only: one-time spawn position.
    };

    //! The load_scene "shm" block: where the shared-memory state channel lives.
    struct StateChannelSpec
    {
        AZStd::string path; //!< Path of the backing file the Python channel memory-maps.
        AZ::u32 headerBytes = sizeof(Protocol::ShmFileHeader); //!< File header size (32 on the wire).
        AZ::u32 slots = 2; //!< Slot count (2: double buffered).
        AZ::u32 slotBytes = 0; //!< Payload capacity of one slot.
    };

    //! A complete, parsed load_scene payload: the pre-resolved scene table plus the state
    //! channel it publishes through. Parsed on the listener thread, consumed on the main thread.
    struct SceneLoadRequest
    {
        AZStd::string sceneId; //!< Scene identifier, diagnostics only.
        AZStd::vector<SceneObjectSpec> objects; //!< State-driven objects, one per frame record.
        AZStd::vector<SceneObjectSpec> statics; //!< Spawn-once objects, placed from their position.
        StateChannelSpec stateChannel; //!< The shared-memory channel the frames arrive on.
    };

    //! Spawns the entities a load_scene message describes and applies per-frame state to them.
    //!
    //! Thread model: every method is main thread only (the engine requires entity
    //! create/activate on the main thread). The listener thread parses control messages into
    //! a SceneLoadRequest; the system component's OnTick hands it here.
    //!
    //! Repeated load_scene calls rebuild from scratch: Clear() destroys every previous entity
    //! (deactivate, then destruct - the entity destructor's own behavior is not relied on)
    //! before the new scene spawns. Scale note: AZ::Transform carries a uniform scale only
    //! (no per-axis scale API), so every entity is spawned at the mean of its size and
    //! flat/elongated placeholders render as cubes of that mean edge.
    class RobotStateMapper final
    {
    public:
        RobotStateMapper() = default;
        ~RobotStateMapper();

        RobotStateMapper(const RobotStateMapper&) = delete;
        RobotStateMapper& operator=(const RobotStateMapper&) = delete;

        //! Destroys any previous scene, then spawns one entity per object and per static and
        //! registers the objects by id for Apply. The box model product is resolved once per
        //! load; when it is missing from the catalog the entities still spawn (invisible but
        //! pose-correct).
        void LoadScene(const SceneLoadRequest& request);

        //! Applies one decoded state frame: per record, looks the object up by id and sets its
        //! world transform (position and xyzw quaternion pass through unchanged). Unknown ids
        //! log one warning per id per scene and are otherwise ignored - never a rebuild.
        void Apply(const Protocol::ObjectStateRecord* records, size_t recordCount, AZ::u64 sequence, double simTime);

        //! Destroys every spawned entity and clears all mappings. Idempotent.
        void Clear();

        bool HasScene() const
        {
            return !m_entities.empty();
        }

    private:
        AZ::Entity* SpawnEntity(const SceneObjectSpec& spec, const AZ::Data::AssetId& modelAssetId);

        struct SpawnedEntity
        {
            AZStd::unique_ptr<AZ::Entity> m_entity; //!< Owned runtime entity.
            AZ::s32 m_objectId = 0; //!< Object id; 0 for statics (informational only).
        };

        struct MappedObject
        {
            AZ::Entity* m_entity = nullptr; //!< The entity this id drives.
            float m_uniformScale = 1.0f; //!< Per-object scale to preserve across SetWorldTM calls.
        };

        AZStd::vector<SpawnedEntity> m_entities; //!< Every spawned entity, in spawn order.
        AZStd::unordered_map<AZ::s32, MappedObject> m_objectsById; //!< State-driven objects by id.
        AZStd::unordered_set<AZ::s32> m_warnedUnknownIds; //!< Anti-spam: one unknown-id warning per id.
        AZ::u64 m_appliedFrames = 0; //!< Total frames applied since the last LoadScene (liveness log).
    };
} // namespace IsaacLabBridge
