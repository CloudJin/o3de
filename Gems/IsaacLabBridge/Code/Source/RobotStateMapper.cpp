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
#include <AtomLyIntegration/CommonFeatures/Material/MaterialComponentBus.h>
#include <AtomLyIntegration/CommonFeatures/Material/MaterialComponentConstants.h>
#include <AtomLyIntegration/CommonFeatures/Mesh/MeshComponentBus.h>
#include <AtomLyIntegration/CommonFeatures/Mesh/MeshComponentConstants.h>
#include <AzCore/Asset/AssetManagerBus.h>
#include <AzCore/Component/Entity.h>
#include <AzCore/Component/NonUniformScaleBus.h>
#include <AzCore/Component/TransformBus.h>
#include <AzCore/Debug/Trace.h>
#include <AzCore/Math/Color.h>
#include <AzCore/Math/Transform.h>
#include <AzCore/Memory/Memory_fwd.h>
#include <AzCore/std/any.h>
#include <AzFramework/Components/NonUniformScaleComponent.h>
#include <AzFramework/Components/TransformComponent.h>
#include <AzFramework/Entity/GameEntityContextBus.h>

#include <cctype>

namespace IsaacLabBridge
{
    namespace
    {
        // How long queued material overrides wait for their model to load before they are
        // abandoned with a warning. Generous: large meshes load asynchronously after spawn.
        constexpr AZ::u64 MaterialOverrideTimeoutMs = 60000;

        // Atom StandardPBR property names the overrides write (the AssetProcessor converts
        // glTF materials to StandardPBR).
        constexpr const char* BaseColorProperty = "baseColor.color";
        constexpr const char* RoughnessProperty = "roughness.factor";
        constexpr const char* MetallicProperty = "metallic.factor";

        // Lower-cased with every non-alphanumeric character folded to '_': the fallback match
        // for a slot label the importer may have sanitized (glTF "subset:subset" can come back
        // with the ':' replaced).
        AZStd::string SanitizedLabel(const AZStd::string& label)
        {
            AZStd::string result;
            result.reserve(label.size());
            for (const char character : label)
            {
                const bool isAlnum = (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') ||
                    (character >= '0' && character <= '9');
                result.push_back(isAlnum ? static_cast<char>(tolower(static_cast<unsigned char>(character))) : '_');
            }
            return result;
        }

        AZ::Transform LocalTransformOf(const VisualSpec& visual)
        {
            // AZ::Quaternion(x, y, z, w) takes xyzw components, as the payload carries them.
            const AZ::Quaternion rotation(
                visual.rotationXyzw[0], visual.rotationXyzw[1], visual.rotationXyzw[2], visual.rotationXyzw[3]);
            const AZ::Vector3 position(visual.position[0], visual.position[1], visual.position[2]);
            return AZ::Transform(position, rotation, 1.0f);
        }
    }

    RobotStateMapper::~RobotStateMapper()
    {
        Clear();
    }

    void RobotStateMapper::Clear()
    {
        m_objectsById.clear();
        m_modelAssetIds.clear();
        m_pendingMaterials.clear();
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

        ResolveMeshAssets(request);

        size_t visualCount = 0;
        for (const SceneObjectSpec& object : request.objects)
        {
            MappedObject mapped;
            mapped.m_entityId = SpawnObject(object, mapped.m_meshEntities);
            visualCount += mapped.m_meshEntities.size();
            m_objectsById[object.id] = AZStd::move(mapped);
        }

        for (const SceneObjectSpec& sceneStatic : request.statics)
        {
            AZStd::vector<AZ::EntityId> meshEntities;
            SpawnObject(sceneStatic, meshEntities);
            visualCount += meshEntities.size();
        }

        BridgeLogInfo("Scene '%s' live (mapping version %d): %zu state object(s), %zu static object(s),"
            " %zu visual(s) over %zu shared mesh product(s)",
            request.sceneId.c_str(), request.mappingVersion, request.objects.size(), request.statics.size(), visualCount,
            request.meshAssets.size());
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
            // through the same way. The owner carries no scale: each visual child keeps its own
            // local transform and non-uniform scale, so it follows the link rigidly.
            const AZ::Quaternion rotation(
                record.quatXyzw[0], record.quatXyzw[1], record.quatXyzw[2], record.quatXyzw[3]);
            const AZ::Vector3 position(record.position[0], record.position[1], record.position[2]);
            const AZ::Transform worldTransform(position, rotation, 1.0f);
            AZ::TransformBus::Event(entityId, &AZ::TransformBus::Events::SetWorldTM, worldTransform);

            // Bit 0 of flags is visibility. Only a change reaches the mesh components (one per
            // visual), so the steady state (every record visible) costs one compare per record.
            const bool visible = (record.flags & Protocol::ObjectFlagVisible) != 0;
            if (visible != mapped->second.m_visible)
            {
                for (const AZ::EntityId& meshEntityId : mapped->second.m_meshEntities)
                {
                    AZ::Render::MeshComponentRequestBus::Event(
                        meshEntityId, &AZ::Render::MeshComponentRequestBus::Events::SetVisibility, visible);
                }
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

    void RobotStateMapper::ResolveMeshAssets(const SceneLoadRequest& request)
    {
        // One catalog lookup per product, however many visuals share it (mesh_asset_id is a
        // content hash, so identical geometry arrives once). The lookup never auto-registers;
        // a miss leaves that product's visuals invisible but pose-correct.
        for (const MeshAssetSpec& meshAsset : request.meshAssets)
        {
            AZ::Data::AssetId modelAssetId;
            AZ::Data::AssetCatalogRequestBus::BroadcastResult(
                modelAssetId, &AZ::Data::AssetCatalogRequestBus::Events::GetAssetIdByPath,
                meshAsset.o3deProduct.c_str(), AZ::RPI::ModelAsset::RTTI_Type(), false);
            if (!modelAssetId.IsValid())
            {
                BridgeLogError("Mesh '%s': model product '%s' was not found in the asset catalog; its visuals"
                    " spawn without geometry (poses stay correct). Has the AssetProcessor built it?",
                    meshAsset.meshAssetId.c_str(), meshAsset.o3deProduct.c_str());
            }
            m_modelAssetIds[meshAsset.meshAssetId] = modelAssetId;
        }
    }

    AZ::EntityId RobotStateMapper::CreateEntity(const AZStd::string& name, bool withMesh, bool withMaterial)
    {
        // Create, configure, and activate through the game entity context - never as a bare
        // AZ::Entity. MeshComponentController::Activate resolves its MeshFeatureProcessor
        // through the entity's owning context (EntityIdContextQueryBus) -> Main
        // AzFramework::Scene -> RPI::Scene subsystem, so a context-less entity reports
        // "Unable to find a MeshFeatureProcessorInterface" and never renders. CreateGameEntity
        // hands back an entity in the Init state with runtime activation deferred, which is
        // exactly what adding components before activation needs.
        const char* entityName = name.empty() ? "IsaacLabBridgeObject" : name.c_str();
        AZ::Entity* entity = nullptr;
        AzFramework::GameEntityContextRequestBus::BroadcastResult(
            entity, &AzFramework::GameEntityContextRequestBus::Events::CreateGameEntity, entityName);
        if (entity == nullptr)
        {
            BridgeLogError("Game entity context refused to create entity '%s'; it stays absent from the viewport",
                entityName);
            return AZ::EntityId();
        }

        entity->CreateComponent<AzFramework::TransformComponent>();
        if (withMesh)
        {
            // NonUniformScale carries the visual's per-axis scale (AZ::Transform is uniform
            // only); the mesh component picks it up through NonUniformScaleRequestBus.
            entity->CreateComponent<AzFramework::NonUniformScaleComponent>();
            entity->CreateComponent(AZ::Render::MeshComponentTypeId);
            if (withMaterial)
            {
                entity->CreateComponent(AZ::Render::MaterialComponentTypeId);
            }
        }

        // Activate through the context as well, so the ownership registration is complete
        // before MeshComponentController::Activate performs its feature-processor lookup.
        AzFramework::GameEntityContextRequestBus::Broadcast(
            &AzFramework::GameEntityContextRequestBus::Events::ActivateGameEntity, entity->GetId());
        return entity->GetId();
    }

    AZ::EntityId RobotStateMapper::SpawnObject(const SceneObjectSpec& spec, AZStd::vector<AZ::EntityId>& outMeshEntities)
    {
        // The owner is what state frames drive (objects) or the world origin (statics): its
        // visuals hang below it with their local transforms, so the link pose and the visual
        // offsets compose exactly as local_to_link specified.
        const AZ::EntityId ownerId = CreateEntity(spec.name, false, false);
        if (!ownerId.IsValid())
        {
            BridgeLogError("Object '%s' (id %d) was not spawned; its state records will be ignored",
                spec.name.c_str(), spec.id);
            return ownerId;
        }
        m_entities.push_back(SpawnedEntity{ ownerId, spec.id });
        AZ::TransformBus::Event(ownerId, &AZ::TransformBus::Events::SetWorldTM, AZ::Transform::CreateIdentity());

        for (size_t visualIndex = 0; visualIndex < spec.visuals.size(); ++visualIndex)
        {
            const VisualSpec& visual = spec.visuals[visualIndex];
            const AZStd::string visualName = AZStd::string::format("%s/visual_%zu", spec.name.c_str(), visualIndex);
            const AZ::EntityId visualId = CreateEntity(visualName, true, !visual.materials.empty());
            if (!visualId.IsValid())
            {
                continue;
            }
            m_entities.push_back(SpawnedEntity{ visualId, spec.id });
            outMeshEntities.push_back(visualId);

            AZ::TransformBus::Event(visualId, &AZ::TransformBus::Events::SetParent, ownerId);
            AZ::TransformBus::Event(visualId, &AZ::TransformBus::Events::SetLocalTM, LocalTransformOf(visual));
            AZ::NonUniformScaleRequestBus::Event(visualId, &AZ::NonUniformScaleRequests::SetScale,
                AZ::Vector3(visual.scale[0], visual.scale[1], visual.scale[2]));

            const auto modelAsset = m_modelAssetIds.find(visual.meshAssetId);
            if (modelAsset != m_modelAssetIds.end() && modelAsset->second.IsValid())
            {
                AZ::Render::MeshComponentRequestBus::Event(
                    visualId, &AZ::Render::MeshComponentRequestBus::Events::SetModelAssetId, modelAsset->second);
            }
            if (!visual.materials.empty())
            {
                m_pendingMaterials.push_back(
                    PendingMaterials{ visualId, visualName, visual.materials, WallClockMs() + MaterialOverrideTimeoutMs });
            }
        }

        BridgeLogInfo("Spawned %s object '%s' (id %d) with %zu visual(s)", spec.isStatic ? "static" : "state",
            spec.name.c_str(), spec.id, outMeshEntities.size());
        return ownerId;
    }

    void RobotStateMapper::Tick()
    {
        if (m_pendingMaterials.empty())
        {
            return;
        }
        const AZ::u64 nowMs = WallClockMs();
        for (size_t index = 0; index < m_pendingMaterials.size();)
        {
            const PendingMaterials& pending = m_pendingMaterials[index];
            bool done = TryApplyMaterials(pending.m_entityId, pending.m_entityName, pending.m_overrides);
            if (!done && nowMs > pending.m_deadlineMs)
            {
                BridgeLogWarning("Visual '%s': its model exposed no material slots within %llu ms;"
                    " the material overrides were not applied (it renders with the model's defaults)",
                    pending.m_entityName.c_str(), static_cast<unsigned long long>(MaterialOverrideTimeoutMs));
                done = true;
            }
            if (done)
            {
                m_pendingMaterials.erase(m_pendingMaterials.begin() + index);
            }
            else
            {
                ++index;
            }
        }
    }

    bool RobotStateMapper::TryApplyMaterials(const AZ::EntityId& entityId, const AZStd::string& entityName,
        const AZStd::vector<MaterialOverrideSpec>& overrides) const
    {
        // Slot ids come from the loaded model asset, so the label map stays empty until the
        // mesh component has its model: keep the overrides queued until then.
        AZ::Render::MaterialAssignmentLabelMap labels;
        AZ::Render::MaterialConsumerRequestBus::EventResult(
            labels, entityId, &AZ::Render::MaterialConsumerRequestBus::Events::GetMaterialLabels);
        AZStd::vector<AZStd::pair<AZ::Render::MaterialAssignmentId, AZStd::string>> slots;
        for (const auto& label : labels)
        {
            // Model-wide slot ids only: one override covers every LOD of that slot. Same test as
            // MaterialAssignmentId::IsSlotIdOnly, spelled out on the public members because that
            // function lives in the CommonFeatures static library this gem does not link.
            if (label.first.m_lodIndex == AZ::Render::MaterialAssignmentId::NonLodIndex &&
                label.first.m_materialSlotStableId != AZ::RPI::ModelMaterialSlot::InvalidStableId)
            {
                slots.emplace_back(label.first, label.second);
            }
        }
        if (slots.empty())
        {
            return false;
        }

        for (const MaterialOverrideSpec& material : overrides)
        {
            // Exact glTF material name first; then the sanitized form; then, for a single-slot
            // model with a single override, the only slot there is.
            const AZ::Render::MaterialAssignmentId* slotId = nullptr;
            for (const auto& slot : slots)
            {
                if (slot.second == material.slot)
                {
                    slotId = &slot.first;
                    break;
                }
            }
            if (slotId == nullptr)
            {
                const AZStd::string wanted = SanitizedLabel(material.slot);
                for (const auto& slot : slots)
                {
                    if (SanitizedLabel(slot.second) == wanted)
                    {
                        slotId = &slot.first;
                        break;
                    }
                }
            }
            if (slotId == nullptr && slots.size() == 1 && overrides.size() == 1)
            {
                slotId = &slots.front().first;
                BridgeLogInfo("Visual '%s': material slot '%s' matched the model's only slot '%s'",
                    entityName.c_str(), material.slot.c_str(), slots.front().second.c_str());
            }
            if (slotId == nullptr)
            {
                AZStd::string available;
                for (const auto& slot : slots)
                {
                    available += available.empty() ? "" : ", ";
                    available += slot.second;
                }
                BridgeLogWarning("Visual '%s': the model has no material slot '%s' (slots: %s); that override is skipped",
                    entityName.c_str(), material.slot.c_str(), available.c_str());
                continue;
            }

            if (material.hasBaseColor)
            {
                const AZ::Color baseColor(material.baseColor[0], material.baseColor[1], material.baseColor[2], 1.0f);
                AZ::Render::MaterialComponentRequestBus::Event(entityId,
                    &AZ::Render::MaterialComponentRequestBus::Events::SetPropertyValue, *slotId,
                    AZStd::string(BaseColorProperty), AZStd::any(baseColor));
            }
            if (material.hasRoughness)
            {
                AZ::Render::MaterialComponentRequestBus::Event(entityId,
                    &AZ::Render::MaterialComponentRequestBus::Events::SetPropertyValue, *slotId,
                    AZStd::string(RoughnessProperty), AZStd::any(material.roughness));
            }
            if (material.hasMetallic)
            {
                AZ::Render::MaterialComponentRequestBus::Event(entityId,
                    &AZ::Render::MaterialComponentRequestBus::Events::SetPropertyValue, *slotId,
                    AZStd::string(MetallicProperty), AZStd::any(material.metallic));
            }
        }
        BridgeLogInfo("Visual '%s': applied %zu material override(s)", entityName.c_str(), overrides.size());
        return true;
    }
} // namespace IsaacLabBridge
