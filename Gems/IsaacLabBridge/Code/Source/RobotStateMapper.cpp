/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#include <IsaacLabBridge/RobotStateMapper.h>

#include "BridgeLogging.h"

#include <Atom/RPI.Reflect/Model/ModelAsset.h>
#include <AtomLyIntegration/CommonFeatures/Mesh/MeshComponentBus.h>
#include <AtomLyIntegration/CommonFeatures/Mesh/MeshComponentConstants.h>
#include <AzCore/Asset/AssetManagerBus.h>
#include <AzCore/Component/Entity.h>
#include <AzCore/Component/TransformBus.h>
#include <AzCore/Debug/Trace.h>
#include <AzCore/Math/Transform.h>
#include <AzCore/Memory/Memory_fwd.h>
#include <AzFramework/Components/TransformComponent.h>
#include <AzFramework/Entity/GameEntityContextBus.h>

namespace IsaacLabBridge
{
    namespace
    {
        // Product path of the engine's 1x1x1 placeholder box (PrimitiveAssets gem) as built
        // into the project asset cache.
        constexpr const char* BoxModelProductPath = "objects/_primitives/_box_1x1.fbx.azmodel";

        // AZ::Transform carries a uniform scale only (AzCore/Math/Transform.h exposes no
        // per-axis CreateScale/SetScale), so every placeholder renders as a cube of the mean
        // of its advertised size: flat or elongated objects are visually distorted while
        // their poses stay exact. Known limitation, tracked with the bridge report.
        float UniformScaleOf(const SceneObjectSpec& spec)
        {
            return (spec.size[0] + spec.size[1] + spec.size[2]) / 3.0f;
        }
    }

    RobotStateMapper::~RobotStateMapper()
    {
        Clear();
    }

    void RobotStateMapper::Clear()
    {
        m_objectsById.clear();
        m_warnedUnknownIds.clear();
        m_appliedFrames = 0;

        // Ownership is the game entity context's: hand each entity back through the bus.
        // DestroyGameEntity deactivates immediately (the entity detaches from rendering
        // right away) and frees the entity on the next engine tick, which is safe against
        // destroying during activation.
        for (const SpawnedEntity& entry : m_entities)
        {
            if (entry.m_entityId.IsValid())
            {
                AzFramework::GameEntityContextRequestBus::Broadcast(
                    &AzFramework::GameEntityContextRequestBus::Events::DestroyGameEntity, entry.m_entityId);
            }
        }
        m_entities.clear();
    }

    void RobotStateMapper::LoadScene(const SceneLoadRequest& request)
    {
        // Repeated load_scene rebuilds from scratch: destroy every previous entity first,
        // then spawn the new scene.
        Clear();

        // The game entity context is the only sanctioned owner of runtime gameplay entities:
        // it is registered with the Main AzFramework::Scene, whose RPI::Scene subsystem the
        // MeshFeatureProcessor lookup resolves through. Without it nothing can render, so a
        // missing context fails the load loudly instead of spawning invisible entities.
        AzFramework::EntityContext* gameEntityContext = nullptr;
        AzFramework::GameEntityContextRequestBus::BroadcastResult(
            gameEntityContext, &AzFramework::GameEntityContextRequestBus::Events::GetGameEntityContextInstance);
        if (gameEntityContext == nullptr)
        {
            BridgeLogError("Game entity context is unavailable; cannot spawn scene '%s'"
                " (entities would be invisible). Check that the GameEntityContext system component is active.",
                request.sceneId.c_str());
            return;
        }

        // Resolve the placeholder box product once per scene. The catalog answer is only a
        // lookup (never auto-registers); a miss leaves the entities invisible but pose-correct.
        AZ::Data::AssetId boxAssetId;
        AZ::Data::AssetCatalogRequestBus::BroadcastResult(
            boxAssetId, &AZ::Data::AssetCatalogRequestBus::Events::GetAssetIdByPath,
            BoxModelProductPath, AZ::RPI::ModelAsset::RTTI_Type(), false);
        if (!boxAssetId.IsValid())
        {
            BridgeLogError("Box model asset '%s' was not found in the asset catalog;"
                " scene entities will spawn without visible geometry (poses stay correct)",
                BoxModelProductPath);
        }

        for (const SceneObjectSpec& object : request.objects)
        {
            AZ::EntityId entityId = SpawnEntity(object, boxAssetId);
            m_objectsById[object.id] = MappedObject{ entityId, UniformScaleOf(object) };
            m_entities.push_back(SpawnedEntity{ entityId, object.id });
        }

        for (const SceneObjectSpec& sceneStatic : request.statics)
        {
            AZ::EntityId entityId = SpawnEntity(sceneStatic, boxAssetId);
            m_entities.push_back(SpawnedEntity{ entityId, 0 });
        }

        BridgeLogInfo("Scene '%s' live: %zu state object(s), %zu static object(s)",
            request.sceneId.c_str(), request.objects.size(), request.statics.size());
    }

    void RobotStateMapper::Apply(const Protocol::ObjectStateRecord* records, size_t recordCount, AZ::u64 sequence,
        double simTime, AZ::u32 publishTimeMs)
    {
        if (records == nullptr)
        {
            return;
        }

        if (publishTimeMs != 0)
        {
            // Both clocks are the same machine's wall clock, truncated to 32 bits: unsigned
            // subtraction is wrap-safe, and the publish stamp predates this apply.
            const AZ::u32 latencyMs = static_cast<AZ::u32>(WallClockMs()) - publishTimeMs;
            if (m_latency.m_count == 0 || latencyMs < m_latency.m_minMs)
            {
                m_latency.m_minMs = latencyMs;
            }
            if (m_latency.m_count == 0 || latencyMs > m_latency.m_maxMs)
            {
                m_latency.m_maxMs = latencyMs;
            }
            m_latency.m_sumMs += latencyMs;
            ++m_latency.m_count;
        }

        for (size_t recordIndex = 0; recordIndex < recordCount; ++recordIndex)
        {
            const Protocol::ObjectStateRecord& record = records[recordIndex];
            auto mapped = m_objectsById.find(record.objectId);
            if (mapped == m_objectsById.end())
            {
                // Unknown id: one warning per id per scene; the scene is never rebuilt over it.
                if (m_warnedUnknownIds.insert(record.objectId).second)
                {
                    BridgeLogWarning("State frame %llu references object id %d, which is not in the current scene; ignoring it",
                        static_cast<unsigned long long>(sequence), record.objectId);
                }
                continue;
            }
            const AZ::EntityId entityId = mapped->second.m_entityId;
            if (!entityId.IsValid())
            {
                if (m_warnedUnknownIds.insert(record.objectId).second)
                {
                    BridgeLogWarning("State frame %llu references object id %d whose entity is missing; ignoring it",
                        static_cast<unsigned long long>(sequence), record.objectId);
                }
                continue;
            }

            // AZ::Quaternion(x, y, z, w) takes xyzw components - the wire record's quatXyzw
            // passes through unchanged (no reordering, no renormalization). Position passes
            // through the same way; the per-object uniform scale is restored from the spawn.
            const AZ::Quaternion rotation(
                record.quatXyzw[0], record.quatXyzw[1], record.quatXyzw[2], record.quatXyzw[3]);
            const AZ::Vector3 position(record.position[0], record.position[1], record.position[2]);
            const AZ::Transform worldTransform(position, rotation, mapped->second.m_uniformScale);
            AZ::TransformBus::Event(entityId, &AZ::TransformBus::Events::SetWorldTM, worldTransform);

            // Bit 0 of flags is visibility. Only a change reaches the mesh component, so the
            // steady state (every record visible) costs one compare per record.
            const bool visible = (record.flags & Protocol::ObjectFlagVisible) != 0;
            if (visible != mapped->second.m_visible)
            {
                AZ::Render::MeshComponentRequestBus::Event(
                    entityId, &AZ::Render::MeshComponentRequestBus::Events::SetVisibility, visible);
                mapped->second.m_visible = visible;
            }
        }

        ++m_appliedFrames;
        // Low-frequency liveness marker - the first frame, then every 300th - proving the
        // state channel is flowing without per-frame log spam.
        if (m_appliedFrames == 1 || m_appliedFrames % 300 == 0)
        {
            if (m_latency.m_count > 0)
            {
                BridgeLogInfo("Applied state frame %llu (sim time %.3f s, %zu object(s), %llu frame(s) applied);"
                    " publish-to-apply latency over %llu frame(s): min %u ms, mean %.1f ms, max %u ms",
                    static_cast<unsigned long long>(sequence), simTime, recordCount,
                    static_cast<unsigned long long>(m_appliedFrames), static_cast<unsigned long long>(m_latency.m_count),
                    m_latency.m_minMs, static_cast<double>(m_latency.m_sumMs) / static_cast<double>(m_latency.m_count),
                    m_latency.m_maxMs);
            }
            else
            {
                BridgeLogInfo("Applied state frame %llu (sim time %.3f s, %zu object(s), %llu frame(s) applied)",
                    static_cast<unsigned long long>(sequence), simTime, recordCount,
                    static_cast<unsigned long long>(m_appliedFrames));
            }
            m_latency = LatencyWindow{};
        }
    }

    AZ::EntityId RobotStateMapper::SpawnEntity(const SceneObjectSpec& spec, const AZ::Data::AssetId& modelAssetId)
    {
        // Create, configure, and activate through the game entity context - never as a bare
        // AZ::Entity. MeshComponentController::Activate resolves its MeshFeatureProcessor
        // through the entity's owning context (EntityIdContextQueryBus) -> Main
        // AzFramework::Scene -> RPI::Scene subsystem, so a context-less entity reports
        // "Unable to find a MeshFeatureProcessorInterface" and never renders. CreateGameEntity
        // hands back an entity in the Init state with runtime activation deferred, which is
        // exactly what adding components before activation needs.
        const char* entityName = spec.name.empty() ? "IsaacLabBridgeObject" : spec.name.c_str();
        AZ::Entity* entity = nullptr;
        AzFramework::GameEntityContextRequestBus::BroadcastResult(
            entity, &AzFramework::GameEntityContextRequestBus::Events::CreateGameEntity, entityName);
        if (entity == nullptr)
        {
            BridgeLogError("Game entity context refused to create entity '%s'; the object stays absent"
                " from the viewport (its state records will be ignored)",
                entityName);
            return AZ::EntityId();
        }

        entity->CreateComponent<AzFramework::TransformComponent>();
        entity->CreateComponent(AZ::Render::MeshComponentTypeId);

        // Activate through the context as well, so the ownership registration is complete
        // before MeshComponentController::Activate performs its feature-processor lookup.
        AzFramework::GameEntityContextRequestBus::Broadcast(
            &AzFramework::GameEntityContextRequestBus::Events::ActivateGameEntity, entity->GetId());

        if (modelAssetId.IsValid())
        {
            AZ::Render::MeshComponentRequestBus::Event(
                entity->GetId(), &AZ::Render::MeshComponentRequestBus::Events::SetModelAssetId, modelAssetId);
        }

        // Objects receive their pose from the first state frame; statics are placed once,
        // here, from their advertised position (identity rotation).
        const float uniformScale = UniformScaleOf(spec);
        const AZ::Vector3 position(spec.position[0], spec.position[1], spec.position[2]);
        const AZ::Transform worldTransform(position, AZ::Quaternion::CreateIdentity(), uniformScale);
        AZ::TransformBus::Event(entity->GetId(), &AZ::TransformBus::Events::SetWorldTM, worldTransform);

        BridgeLogInfo("Spawned %s entity '%s' (id %d, uniform scale %.3f)",
            spec.isStatic ? "static" : "state", spec.name.c_str(), spec.id, uniformScale);
        return entity->GetId();
    }
} // namespace IsaacLabBridge
