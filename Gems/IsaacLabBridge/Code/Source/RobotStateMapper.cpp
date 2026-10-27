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

        // Deactivate explicitly before destruction: teardown must not depend on what the
        // entity destructor does (or does not do) with an active entity.
        for (SpawnedEntity& entry : m_entities)
        {
            if (entry.m_entity && entry.m_entity->GetState() == AZ::Entity::State::Active)
            {
                entry.m_entity->Deactivate();
            }
        }
        m_entities.clear(); // unique_ptr destruction finishes the job
    }

    void RobotStateMapper::LoadScene(const SceneLoadRequest& request)
    {
        // Repeated load_scene rebuilds from scratch: destroy every previous entity first,
        // then spawn the new scene.
        Clear();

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
            AZ::Entity* entity = SpawnEntity(object, boxAssetId);
            m_objectsById[object.id] = MappedObject{ entity, UniformScaleOf(object) };
            m_entities.push_back(SpawnedEntity{ AZStd::unique_ptr<AZ::Entity>(entity), object.id });
        }

        for (const SceneObjectSpec& sceneStatic : request.statics)
        {
            AZ::Entity* entity = SpawnEntity(sceneStatic, boxAssetId);
            m_entities.push_back(SpawnedEntity{ AZStd::unique_ptr<AZ::Entity>(entity), 0 });
        }

        BridgeLogInfo("Scene '%s' live: %zu state object(s), %zu static object(s)",
            request.sceneId.c_str(), request.objects.size(), request.statics.size());
    }

    void RobotStateMapper::Apply(
        const Protocol::ObjectStateRecord* records, size_t recordCount, AZ::u64 sequence, double simTime)
    {
        if (records == nullptr)
        {
            return;
        }

        for (size_t recordIndex = 0; recordIndex < recordCount; ++recordIndex)
        {
            const Protocol::ObjectStateRecord& record = records[recordIndex];
            const auto mapped = m_objectsById.find(record.objectId);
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
            AZ::Entity* entity = mapped->second.m_entity;
            if (entity == nullptr)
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
            AZ::TransformBus::Event(entity->GetId(), &AZ::TransformBus::Events::SetWorldTM, worldTransform);
        }

        ++m_appliedFrames;
        // Low-frequency liveness marker - the first frame, then every 300th - proving the
        // state channel is flowing without per-frame log spam.
        if (m_appliedFrames == 1 || m_appliedFrames % 300 == 0)
        {
            BridgeLogInfo("Applied state frame %llu (sim time %.3f s, %zu object(s), %llu frame(s) applied)",
                static_cast<unsigned long long>(sequence), simTime, recordCount,
                static_cast<unsigned long long>(m_appliedFrames));
        }
    }

    AZ::Entity* RobotStateMapper::SpawnEntity(const SceneObjectSpec& spec, const AZ::Data::AssetId& modelAssetId)
    {
        // Runtime-entity recipe (engine precedent, FastNoiseTest.cpp): plain AZ::Entity with
        // the runtime TransformComponent and the MeshComponent (by TypeId), Init, Activate,
        // then point the mesh at the placeholder box product.
        AZ::Entity* entity = aznew AZ::Entity(spec.name.empty() ? "IsaacLabBridgeObject" : spec.name.c_str());
        entity->CreateComponent<AzFramework::TransformComponent>();
        entity->CreateComponent(AZ::Render::MeshComponentTypeId);
        entity->Init();
        entity->Activate();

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
        return entity;
    }
} // namespace IsaacLabBridge
