/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#include "IsaacLabBridgeSystemComponent.h"

#include <IsaacLabBridge/IsaacLabBridgeTypeIds.h>

#include "BridgeLogging.h"

#include <AzCore/Debug/Trace.h>
#include <AzCore/Component/ComponentApplicationBus.h>
#include <AzCore/Component/Entity.h>
#include <AzCore/Component/TransformBus.h>
#include <AzCore/JSON/document.h>
#include <AzCore/JSON/stringbuffer.h>
#include <AzCore/JSON/writer.h>
#include <AzCore/Math/Transform.h>
#include <AzCore/Math/Vector3.h>
#include <AzCore/Serialization/SerializeContext.h>
#include <AzCore/Socket/AzSocket.h>
#include <AzCore/std/parallel/lock.h>
#include <AzCore/std/string/string.h>

namespace IsaacLabBridge
{
    namespace
    {
        // Control-channel endpoint; must match transport.DEFAULT_CONTROL_PORT on the Python side.
        constexpr AZ::u16 ControlChannelPort = 7432;
        constexpr const char* ControlChannelHost = "127.0.0.1";

        // Wire protocol version this bridge implements; must stay in sync with
        // isaaclab_o3de.bridge.protocol (snake_case field names, newline framing).
        constexpr AZ::s32 SupportedProtocolVersion = Protocol::StateFrameVersion;

        // Scene mapping versions (isaaclab_o3de.scene_import.robot_mapping SUPPORTED_MAPPING_VERSIONS)
        // this bridge can spawn: 1 = placeholder boxes, 2 = kit meshes. Independent of the protocol version -
        // the handshake advertises the list and refuses a client that asks for anything else,
        // so a scene the bridge cannot spawn fails at connect instead of dropping every frame.
        constexpr AZ::s32 SupportedMappingVersions[] = { 1, 2 };

        bool IsSupportedMappingVersion(AZ::s32 mappingVersion)
        {
            for (const AZ::s32 supported : SupportedMappingVersions)
            {
                if (supported == mappingVersion)
                {
                    return true;
                }
            }
            return false;
        }

        //! Reads an optional integer member; false when it is absent or not an integer.
        bool ReadInt(const rapidjson::Value& owner, const char* key, AZ::s32& outValue)
        {
            const rapidjson::Value::ConstMemberIterator member = owner.FindMember(key);
            if (member == owner.MemberEnd() || !member->value.IsInt())
            {
                return false;
            }
            outValue = member->value.GetInt();
            return true;
        }

        // How long a single socket poll waits before re-checking the stop flag. Every wait in
        // the listener uses this poll interval, so deactivation joins the thread within one
        // interval instead of blocking on a kernel socket call.
        constexpr AZ::s32 SocketPollMicroseconds = 200000;

        // One liveness heartbeat per 300 polls = one line every ~60 s of idle accepting. Quiet
        // enough not to spam long-running sessions, still greppable as a liveness marker.
        constexpr AZ::u32 ListenerHeartbeatPollInterval = 300;

        // load_scene parsing (listener thread). The ids arrive pre-assigned in ascending
        // canonical-name order, so no sorting and no id logic happens here - the message is
        // consumed exactly as the Python side computed it. Any schema violation drops the
        // whole message - a scene is applied atomically or not at all - with one log line
        // naming the fault.
        template<size_t Count>
        bool ReadFloats(const rapidjson::Value& owner, const char* key, float (&outValues)[Count])
        {
            const rapidjson::Value::ConstMemberIterator member = owner.FindMember(key);
            if (member == owner.MemberEnd() || !member->value.IsArray() || member->value.Size() != Count)
            {
                return false;
            }
            for (rapidjson::SizeType index = 0; index < static_cast<rapidjson::SizeType>(Count); ++index)
            {
                if (!member->value[index].IsNumber())
                {
                    return false;
                }
                outValues[index] = member->value[index].GetFloat();
            }
            return true;
        }

        bool ReadString(const rapidjson::Value& owner, const char* key, AZStd::string& outValue)
        {
            const rapidjson::Value::ConstMemberIterator member = owner.FindMember(key);
            if (member == owner.MemberEnd() || !member->value.IsString())
            {
                return false;
            }
            outValue.assign(member->value.GetString(), member->value.GetStringLength());
            return true;
        }

        // Optional number: absent is fine (outHas stays false), present-but-not-a-number fails.
        bool ReadOptionalFloat(const rapidjson::Value& owner, const char* key, bool& outHas, float& outValue)
        {
            const rapidjson::Value::ConstMemberIterator member = owner.FindMember(key);
            if (member == owner.MemberEnd())
            {
                return true;
            }
            if (!member->value.IsNumber())
            {
                return false;
            }
            outHas = true;
            outValue = member->value.GetFloat();
            return true;
        }

        // Shared head of every objects/statics entry: the name, and for state-driven objects
        // the kind and the pre-assigned id.
        bool ParseObjectIdentity(const rapidjson::Value& value, bool isStatic, SceneObjectSpec& outSpec)
        {
            if (!value.IsObject() || !ReadString(value, "name", outSpec.name))
            {
                return false;
            }
            outSpec.isStatic = isStatic;
            if (!isStatic)
            {
                // Objects are state-driven: kind and the pre-assigned id are mandatory.
                if (!ReadString(value, "kind", outSpec.kind) || !ReadInt(value, "id", outSpec.id))
                {
                    return false;
                }
            }
            return true;
        }

        // Mapping version 1: a placeholder box of `size` (statics at `position`, identity
        // rotation). It becomes one visual of the shared box product, scaled per axis.
        bool ParseBoxObjectSpec(const rapidjson::Value& value, bool isStatic, SceneObjectSpec& outSpec)
        {
            if (!ParseObjectIdentity(value, isStatic, outSpec))
            {
                return false;
            }
            AZStd::string shape;
            float color[3];
            VisualSpec box;
            box.meshAssetId = BoxMeshAssetId;
            // The color is part of the v1 schema but not applied: the box product has no
            // labelled slot to target (the boxes render with its default material).
            if (!ReadString(value, "shape", shape) || !ReadFloats(value, "size", box.scale) || !ReadFloats(value, "color", color))
            {
                return false;
            }
            if (isStatic && !ReadFloats(value, "position", box.position))
            {
                return false;
            }
            outSpec.visuals.push_back(AZStd::move(box));
            return true;
        }

        bool ParseMaterialOverride(const rapidjson::Value& value, MaterialOverrideSpec& outMaterial)
        {
            if (!value.IsObject() || !ReadString(value, "slot", outMaterial.slot))
            {
                return false;
            }
            if (value.HasMember("base_color"))
            {
                if (!ReadFloats(value, "base_color", outMaterial.baseColor))
                {
                    return false;
                }
                outMaterial.hasBaseColor = true;
            }
            return ReadOptionalFloat(value, "roughness", outMaterial.hasRoughness, outMaterial.roughness) &&
                ReadOptionalFloat(value, "metallic", outMaterial.hasMetallic, outMaterial.metallic);
        }

        // Mapping version 2: the visuals, each referencing a mesh_assets entry by id.
        bool ParseMeshObjectSpec(const rapidjson::Value& value, bool isStatic,
            const AZStd::unordered_set<AZStd::string>& meshAssetIds, SceneObjectSpec& outSpec)
        {
            if (!ParseObjectIdentity(value, isStatic, outSpec))
            {
                return false;
            }
            const rapidjson::Value::ConstMemberIterator visualsMember = value.FindMember("visuals");
            if (visualsMember == value.MemberEnd() || !visualsMember->value.IsArray())
            {
                return false;
            }
            for (rapidjson::SizeType visualIndex = 0; visualIndex < visualsMember->value.Size(); ++visualIndex)
            {
                const rapidjson::Value& visualValue = visualsMember->value[visualIndex];
                VisualSpec visual;
                if (!visualValue.IsObject() || !ReadString(visualValue, "mesh_asset_id", visual.meshAssetId) ||
                    meshAssetIds.find(visual.meshAssetId) == meshAssetIds.end() ||
                    !ReadFloats(visualValue, "position", visual.position) ||
                    !ReadFloats(visualValue, "rotation_xyzw", visual.rotationXyzw) ||
                    !ReadFloats(visualValue, "scale", visual.scale))
                {
                    return false;
                }
                const rapidjson::Value::ConstMemberIterator materialsMember = visualValue.FindMember("materials");
                if (materialsMember == visualValue.MemberEnd() || !materialsMember->value.IsArray())
                {
                    return false;
                }
                for (rapidjson::SizeType materialIndex = 0; materialIndex < materialsMember->value.Size(); ++materialIndex)
                {
                    MaterialOverrideSpec material;
                    if (!ParseMaterialOverride(materialsMember->value[materialIndex], material))
                    {
                        return false;
                    }
                    visual.materials.push_back(AZStd::move(material));
                }
                outSpec.visuals.push_back(AZStd::move(visual));
            }
            return true;
        }

        // The shared geometry table: one entry per content-hashed mesh, unique by id.
        bool ParseMeshAssets(const rapidjson::Value& message, SceneLoadRequest& request,
            AZStd::unordered_set<AZStd::string>& outIds)
        {
            const rapidjson::Value::ConstMemberIterator member = message.FindMember("mesh_assets");
            if (member == message.MemberEnd() || !member->value.IsArray())
            {
                BridgeLogError("Discarding load_scene message: mapping version 2 needs a 'mesh_assets' array");
                return false;
            }
            for (rapidjson::SizeType index = 0; index < member->value.Size(); ++index)
            {
                const rapidjson::Value& value = member->value[index];
                MeshAssetSpec meshAsset;
                if (!value.IsObject() || !ReadString(value, "mesh_asset_id", meshAsset.meshAssetId) ||
                    !ReadString(value, "o3de_product", meshAsset.o3deProduct) || meshAsset.o3deProduct.empty())
                {
                    BridgeLogError("Discarding load_scene message: mesh_assets entry %u violates the schema", index);
                    return false;
                }
                const rapidjson::Value::ConstMemberIterator slotsMember = value.FindMember("material_slots");
                if (slotsMember == value.MemberEnd() || !slotsMember->value.IsArray())
                {
                    BridgeLogError("Discarding load_scene message: mesh_assets entry %u has no material_slots array", index);
                    return false;
                }
                for (rapidjson::SizeType slotIndex = 0; slotIndex < slotsMember->value.Size(); ++slotIndex)
                {
                    const rapidjson::Value& slot = slotsMember->value[slotIndex];
                    if (!slot.IsString())
                    {
                        BridgeLogError("Discarding load_scene message: mesh_assets entry %u has a non-string slot", index);
                        return false;
                    }
                    meshAsset.materialSlots.emplace_back(slot.GetString(), slot.GetStringLength());
                }
                if (!outIds.insert(meshAsset.meshAssetId).second)
                {
                    BridgeLogError("Discarding load_scene message: mesh_asset_id '%s' appears twice in mesh_assets",
                        meshAsset.meshAssetId.c_str());
                    return false;
                }
                request.meshAssets.push_back(AZStd::move(meshAsset));
            }
            return true;
        }

        AZStd::unique_ptr<SceneLoadRequest> ParseLoadSceneMessage(const rapidjson::Document& message, AZ::s32 mappingVersion)
        {
            AZStd::unique_ptr<SceneLoadRequest> request(new SceneLoadRequest());
            request->mappingVersion = mappingVersion;

            // Version 2 names its geometry once in mesh_assets; version 1 boxes all share the
            // placeholder box product.
            AZStd::unordered_set<AZStd::string> meshAssetIds;
            if (mappingVersion >= 2)
            {
                if (!ParseMeshAssets(message, *request, meshAssetIds))
                {
                    return nullptr;
                }
            }
            else
            {
                request->meshAssets.push_back(MeshAssetSpec{ BoxMeshAssetId, BoxModelProductPath, {} });
            }
            auto parseObject = [mappingVersion, &meshAssetIds](const rapidjson::Value& value, bool isStatic, SceneObjectSpec& spec)
            {
                return mappingVersion >= 2 ? ParseMeshObjectSpec(value, isStatic, meshAssetIds, spec)
                                           : ParseBoxObjectSpec(value, isStatic, spec);
            };

            const rapidjson::Value::ConstMemberIterator sceneIdMember = message.FindMember("scene_id");
            if (sceneIdMember != message.MemberEnd() && sceneIdMember->value.IsString())
            {
                request->sceneId.assign(sceneIdMember->value.GetString(), sceneIdMember->value.GetStringLength());
            }

            const rapidjson::Value::ConstMemberIterator objectsMember = message.FindMember("objects");
            if (objectsMember == message.MemberEnd() || !objectsMember->value.IsArray())
            {
                BridgeLogError("Discarding load_scene message: 'objects' is missing or not an array");
                return nullptr;
            }
            for (rapidjson::SizeType index = 0; index < objectsMember->value.Size(); ++index)
            {
                SceneObjectSpec spec;
                if (!parseObject(objectsMember->value[index], false, spec))
                {
                    BridgeLogError("Discarding load_scene message: objects entry %u violates the schema", index);
                    return nullptr;
                }
                request->objects.push_back(AZStd::move(spec));
            }

            const rapidjson::Value::ConstMemberIterator staticsMember = message.FindMember("statics");
            if (staticsMember == message.MemberEnd() || !staticsMember->value.IsArray())
            {
                BridgeLogError("Discarding load_scene message: 'statics' is missing or not an array");
                return nullptr;
            }
            for (rapidjson::SizeType index = 0; index < staticsMember->value.Size(); ++index)
            {
                SceneObjectSpec spec;
                if (!parseObject(staticsMember->value[index], true, spec))
                {
                    BridgeLogError("Discarding load_scene message: statics entry %u violates the schema", index);
                    return nullptr;
                }
                request->statics.push_back(AZStd::move(spec));
            }

            const rapidjson::Value::ConstMemberIterator shmMember = message.FindMember("shm");
            if (shmMember == message.MemberEnd() || !shmMember->value.IsObject())
            {
                BridgeLogError("Discarding load_scene message: 'shm' is missing or not an object");
                return nullptr;
            }
            const rapidjson::Value& shm = shmMember->value;

            const rapidjson::Value::ConstMemberIterator pathMember = shm.FindMember("path");
            if (pathMember == shm.MemberEnd() || !pathMember->value.IsString() || pathMember->value.GetStringLength() == 0)
            {
                BridgeLogError("Discarding load_scene message: shm.path is missing or empty");
                return nullptr;
            }
            request->stateChannel.path.assign(pathMember->value.GetString(), pathMember->value.GetStringLength());

            const rapidjson::Value::ConstMemberIterator headerBytesMember = shm.FindMember("header_bytes");
            if (headerBytesMember == shm.MemberEnd() || !headerBytesMember->value.IsUint())
            {
                BridgeLogError("Discarding load_scene message: shm.header_bytes is missing or not an unsigned integer");
                return nullptr;
            }
            request->stateChannel.headerBytes = headerBytesMember->value.GetUint();

            const rapidjson::Value::ConstMemberIterator slotsMember = shm.FindMember("slots");
            if (slotsMember == shm.MemberEnd() || !slotsMember->value.IsUint())
            {
                BridgeLogError("Discarding load_scene message: shm.slots is missing or not an unsigned integer");
                return nullptr;
            }
            request->stateChannel.slotCount = slotsMember->value.GetUint();

            const rapidjson::Value::ConstMemberIterator slotBytesMember = shm.FindMember("slot_bytes");
            if (slotBytesMember == shm.MemberEnd() || !slotBytesMember->value.IsUint())
            {
                BridgeLogError("Discarding load_scene message: shm.slot_bytes is missing or not an unsigned integer");
                return nullptr;
            }
            request->stateChannel.slotBytes = slotBytesMember->value.GetUint();

            return request;
        }
    }

    AZ_COMPONENT_IMPL(IsaacLabBridgeSystemComponent, "IsaacLabBridgeSystemComponent",
        IsaacLabBridgeSystemComponentTypeId);

    void IsaacLabBridgeSystemComponent::Reflect(AZ::ReflectContext* context)
    {
        if (auto serializeContext = azrtti_cast<AZ::SerializeContext*>(context))
        {
            serializeContext->Class<IsaacLabBridgeSystemComponent, AZ::Component>()
                ->Version(0)
                ;
        }
    }

    void IsaacLabBridgeSystemComponent::GetProvidedServices(AZ::ComponentDescriptor::DependencyArrayType& provided)
    {
        provided.push_back(AZ_CRC_CE("IsaacLabBridgeService"));
    }

    void IsaacLabBridgeSystemComponent::GetIncompatibleServices(AZ::ComponentDescriptor::DependencyArrayType& incompatible)
    {
        incompatible.push_back(AZ_CRC_CE("IsaacLabBridgeService"));
    }

    void IsaacLabBridgeSystemComponent::GetRequiredServices([[maybe_unused]] AZ::ComponentDescriptor::DependencyArrayType& required)
    {
    }

    void IsaacLabBridgeSystemComponent::GetDependentServices([[maybe_unused]] AZ::ComponentDescriptor::DependencyArrayType& dependent)
    {
    }

    IsaacLabBridgeSystemComponent::IsaacLabBridgeSystemComponent()
    {
        if (IsaacLabBridgeInterface::Get() == nullptr)
        {
            IsaacLabBridgeInterface::Register(this);
        }
    }

    IsaacLabBridgeSystemComponent::~IsaacLabBridgeSystemComponent()
    {
        if (IsaacLabBridgeInterface::Get() == this)
        {
            IsaacLabBridgeInterface::Unregister(this);
        }
    }

    void IsaacLabBridgeSystemComponent::Init()
    {
    }

    void IsaacLabBridgeSystemComponent::Activate()
    {
        BridgeLogInfo("System component activated");
        IsaacLabBridgeRequestBus::Handler::BusConnect();
        AZ::TickBus::Handler::BusConnect();

        // P1.5: listen for the P/R viewport shortcuts on the same input notification
        // bus the DefaultLevel fly camera uses. The forwarder only queues outbound
        // JSON lines; the listener thread drains the queue and owns every socket.
        m_inputForwarder.Activate();
        BridgeLogInfo("Keyboard shortcut forwarder active (P toggles pause, R requests reset)");

        // Viewport cursor mode listener (raw input): the first tick restores the visible
        // cursor; afterwards a click captures it for free-look and Escape releases it.
        m_cursorModeController.Activate();

        if (m_listenerThread.joinable())
        {
            // Should not happen: Activate/Deactivate are paired by the component application.
            BridgeLogError("Control-channel listener is already running; refusing to start a second thread");
            return;
        }

        // P0: start the localhost TCP listener the Isaac Lab Python client connects to.
        m_stopRequested.store(false);
        AZStd::thread_desc threadDesc;
        threadDesc.m_name = "IsaacLabBridgeListener";
        m_listenerThread = AZStd::thread(threadDesc, [this] { ListenForControlConnections(); });
    }

    void IsaacLabBridgeSystemComponent::Deactivate()
    {
        // Stop capturing input first: no new outbound messages may be queued after this
        // point, so the listener thread below drains at most what was already queued.
        m_inputForwarder.Deactivate();

        // Raw input capture goes away with it; the controller releases the cursor if it
        // is currently captured, so a deactivating bridge never strands a hidden cursor.
        m_cursorModeController.Deactivate();

        AZ::TickBus::Handler::BusDisconnect();
        IsaacLabBridgeRequestBus::Handler::BusDisconnect();

        if (m_listenerThread.joinable())
        {
            // Every socket wait in the listener is a short poll (SocketPollMicroseconds), so the
            // thread observes the stop flag and exits within one poll interval. All sockets are
            // created and closed inside the listener thread, so this join cannot race a close.
            m_stopRequested.store(true);
            m_listenerThread.join();
            BridgeLogInfo("Control-channel listener stopped");
        }
    }

    void IsaacLabBridgeSystemComponent::OnTick([[maybe_unused]] float deltaTime, [[maybe_unused]] AZ::ScriptTimePoint time)
    {
        // First tick after the engine finished booting: undo CSystem::Init's hidden game
        // cursor so the viewport starts in UI mode (visible cursor, idle camera). The
        // controller is one-shot, so this call is a no-op on every later tick.
        m_cursorModeController.RestoreVisibleCursorOnStartup();

        // Main-thread half of the bridge: apply any load_scene the listener queued, then pull
        // the newest state frame and drive the scene entities with it.
        ProcessPendingSceneLoad();
        m_stateMapper.Tick();
        ReadAndApplyState();
        ProcessPendingCameraView();
    }

    void IsaacLabBridgeSystemComponent::QueuePendingSceneLoad(AZStd::unique_ptr<SceneLoadRequest> request)
    {
        AZStd::lock_guard<AZStd::mutex> lock(m_pendingLoadSceneMutex);
        if (m_pendingLoadScene)
        {
            // The main thread has not consumed the previous request yet; the newest scene wins.
            BridgeLogWarning("A load_scene request is still pending; the newest scene replaces it");
        }
        m_pendingLoadScene = AZStd::move(request);
    }

    void IsaacLabBridgeSystemComponent::ProcessPendingSceneLoad()
    {
        AZStd::unique_ptr<SceneLoadRequest> request;
        {
            AZStd::lock_guard<AZStd::mutex> lock(m_pendingLoadSceneMutex);
            if (m_pendingLoadScene)
            {
                request = AZStd::move(m_pendingLoadScene);
            }
        }
        if (!request)
        {
            return;
        }

        BridgeLogInfo("Applying load_scene '%s': %zu state object(s), %zu static object(s)",
            request->sceneId.c_str(), request->objects.size(), request->statics.size());

        // Main thread: the mapper destroys any previous scene first (a repeated load_scene
        // rebuilds from scratch), then spawns every object and static with its visuals.
        m_stateMapper.LoadScene(*request);

        // Re-open the state channel - the new scene may publish through a different file.
        m_stateReceiver.Close();
        const StateChannelSpec& channel = request->stateChannel;
        if (channel.path.empty())
        {
            BridgeLogWarning("load_scene carried no shared-memory path; poses will not update until the next load_scene");
            return;
        }
        if (m_stateReceiver.Open(channel.path.c_str(), channel.headerBytes, channel.slotCount, channel.slotBytes))
        {
            BridgeLogInfo("State channel ready; pose updates are live");
        }
        else
        {
            BridgeLogError("Failed to open the state channel '%s'; poses will not update until the next load_scene",
                channel.path.c_str());
        }
    }

    void IsaacLabBridgeSystemComponent::ReadAndApplyState()
    {
        // A scene_reset arrives on the listener thread; apply it here on the main thread,
        // before any state read can observe the post-reset sequence restart.
        if (m_sceneResetRequested.exchange(false))
        {
            m_stateReceiver.ResetSequenceGate();
            BridgeLogInfo("Cleared the state-frame sequence gate after scene_reset");
        }

        // No open channel yet (no load_scene arrived, or its open failed): silently skip -
        // idling with no scene is the normal steady state.
        if (!m_stateReceiver.IsOpen())
        {
            return;
        }

        const SceneStateReceiver::ReadResult result = m_stateReceiver.ReadLatest(m_latestFrame);
        if (result == SceneStateReceiver::ReadResult::FrameRead)
        {
            m_stateMapper.Apply(m_latestFrame.records.data(), m_latestFrame.records.size(), m_latestFrame.sequence,
                m_latestFrame.simTime, m_latestFrame.publishTimeMs);
        }
        // NoNewFrame and DroppedFrame stay silent here: the receiver already logs drops once
        // per episode, and an idle or torn writer must not spam the log once per frame.
    }

    void IsaacLabBridgeSystemComponent::ListenForControlConnections()
    {
        BridgeLogInfo("Listener thread starting");

        // AzSock requires a matching Startup/Cleanup pair. On Windows WSAStartup is reference
        // counted and the AZ framework may already have called it, so calling it again is safe.
        AZ::s32 result = AZ::AzSock::Startup();
        BridgeLogInfo("Listener thread: AzSock::Startup returned %d (%s)",
            result, AZ::AzSock::GetStringForError(result));
        if (AZ::AzSock::SocketErrorOccured(result))
        {
            BridgeLogError("AzSock::Startup failed: %s", AZ::AzSock::GetStringForError(result));
            return;
        }

        AZSOCKET listenSocket = AZ::AzSock::Socket();
        if (!AZ::AzSock::IsAzSocketValid(listenSocket))
        {
            BridgeLogError("Failed to create the control-channel listen socket: %s (%d)",
                AZ::AzSock::GetStringForError(static_cast<AZ::s32>(listenSocket)), static_cast<AZ::s32>(listenSocket));
            AZ::AzSock::Cleanup();
            return;
        }
        BridgeLogInfo("Listener thread: listen socket created, handle %d", static_cast<AZ::s32>(listenSocket));

        const AZ::s32 reuseAddrResult = AZ::AzSock::SetSocketOption(listenSocket, AZ::AzSock::AzSocketOption::REUSEADDR, true);
        if (AZ::AzSock::SocketErrorOccured(reuseAddrResult))
        {
            BridgeLogWarning("SetSocketOption(REUSEADDR) failed on the control channel: %s (%d); continuing",
                AZ::AzSock::GetStringForError(reuseAddrResult), reuseAddrResult);
        }

        AZ::AzSock::AzSocketAddress listenAddress;
        if (!listenAddress.SetAddress(ControlChannelHost, ControlChannelPort))
        {
            BridgeLogError("Failed to resolve control-channel address %s:%u",
                ControlChannelHost, static_cast<AZ::u32>(ControlChannelPort));
            AZ::AzSock::CloseSocket(listenSocket);
            AZ::AzSock::Cleanup();
            return;
        }

        result = AZ::AzSock::Bind(listenSocket, listenAddress);
        if (AZ::AzSock::SocketErrorOccured(result))
        {
            BridgeLogError("Failed to bind the control channel to %s:%u: %s (%d)",
                ControlChannelHost, static_cast<AZ::u32>(ControlChannelPort),
                AZ::AzSock::GetStringForError(result), result);
            AZ::AzSock::CloseSocket(listenSocket);
            AZ::AzSock::Cleanup();
            return;
        }

        result = AZ::AzSock::Listen(listenSocket, 1);
        if (AZ::AzSock::SocketErrorOccured(result))
        {
            BridgeLogError("Failed to listen on the control channel: %s (%d)",
                AZ::AzSock::GetStringForError(result), result);
            AZ::AzSock::CloseSocket(listenSocket);
            AZ::AzSock::Cleanup();
            return;
        }

        BridgeLogInfo("Control channel listening on %s:%u", ControlChannelHost,
            static_cast<AZ::u32>(ControlChannelPort));

        // Serve connections until the component deactivates. After every connection ends -
        // clean shutdown request, peer disconnect, or socket error, each logged inside
        // ServeControlConnection - the listener returns to the accept loop and waits for the
        // next client; the listen socket stays open for the lifetime of the listener.
        AZ::u32 pollCount = 0;
        while (!m_stopRequested.load())
        {
            const SocketWaitResult waitResult = WaitUntilReadableOrStop(listenSocket);
            ++pollCount;
            if (waitResult == SocketWaitResult::Timeout)
            {
                // No client is connected while the accept loop idles: any shortcut key
                // pressed in the meantime cannot be delivered, so drop the queued
                // messages (warning once per disconnected episode) instead of letting
                // the queue grow without bound.
                DropQueuedShortcutMessages();

                if (pollCount % ListenerHeartbeatPollInterval == 0)
                {
                    BridgeLogInfo("listener alive, poll %u (listen socket handle %d)",
                        pollCount, static_cast<AZ::s32>(listenSocket));
                }
                continue;
            }
            if (waitResult != SocketWaitResult::Readable)
            {
                break;
            }

            AZ::AzSock::AzSocketAddress peerAddress;
            AZSOCKET connectionSocket = AZ::AzSock::Accept(listenSocket, peerAddress);
            if (!AZ::AzSock::IsAzSocketValid(connectionSocket))
            {
                BridgeLogError("Accept failed on the control channel: %s (%d)",
                    AZ::AzSock::GetStringForError(static_cast<AZ::s32>(connectionSocket)),
                    static_cast<AZ::s32>(connectionSocket));
                break;
            }

            BridgeLogInfo("Control channel accepted a client connection from %s",
                peerAddress.GetAddress().c_str());
            AZ::AzSock::EnableTCPNoDelay(connectionSocket, true);

            // A new connection opens a fresh drop-warning episode: a shortcut pressed
            // while this client is away (and dropped with one warning) warns again if
            // the next client also goes away before the key press is delivered.
            m_shortcutDropWarned = false;

            ServeControlConnection(connectionSocket);

            if (!m_stopRequested.load())
            {
                BridgeLogInfo("Control channel re-listening for the next connection on %s:%u",
                    ControlChannelHost, static_cast<AZ::u32>(ControlChannelPort));
            }
        }

        if (AZ::AzSock::IsAzSocketValid(listenSocket))
        {
            AZ::AzSock::CloseSocket(listenSocket);
        }
        AZ::AzSock::Cleanup();
        BridgeLogInfo("Control-channel listener thread exiting");
    }

    void IsaacLabBridgeSystemComponent::ServeControlConnection(AZSOCKET connectionSocket)
    {
        AZStd::string pendingLine;
        char chunk[4096];

        while (!m_stopRequested.load())
        {
            const SocketWaitResult waitResult = WaitUntilReadableOrStop(connectionSocket);
            if (waitResult == SocketWaitResult::Timeout)
            {
                // An idle control connection is normal: the Python client only speaks when a
                // heartbeat (every 2 s) or a real message is due, so idle polls must keep
                // waiting. Only an error, a stop request, or a peer disconnect ends the session.
                //
                // The same idle poll is the outbound pump: shortcut keys pressed on the
                // main thread land in the forwarder's queue, and only this thread (the
                // socket's owner) may send them. A failed send drops the connection.
                if (!FlushQueuedShortcutMessages(connectionSocket))
                {
                    break;
                }
                continue;
            }
            if (waitResult != SocketWaitResult::Readable)
            {
                if (waitResult == SocketWaitResult::Error)
                {
                    BridgeLogError("Control-channel socket poll failed; dropping the connection");
                }
                break;
            }

            const AZ::s32 received = AZ::AzSock::Recv(connectionSocket, chunk, static_cast<AZ::s32>(sizeof(chunk)), 0);
            if (received == 0)
            {
                BridgeLogInfo("Control-channel peer disconnected");
                break;
            }
            if (AZ::AzSock::SocketErrorOccured(received))
            {
                BridgeLogError("Control-channel receive failed: %s (%d)",
                    AZ::AzSock::GetStringForError(received), received);
                break;
            }

            pendingLine.append(chunk, static_cast<size_t>(received));

            // Drain every complete newline-terminated message currently buffered.
            size_t newlinePos = pendingLine.find('\n');
            while (newlinePos != AZStd::string::npos)
            {
                AZStd::string line(pendingLine.substr(0, newlinePos));
                pendingLine.erase(0, newlinePos + 1);
                if (!line.empty() && line.back() == '\r')
                {
                    // Tolerate CRLF line endings.
                    line.erase(line.size() - 1);
                }
                if (!line.empty() && !HandleControlLine(connectionSocket, line))
                {
                    // The peer requested shutdown (or the reply send failed); close now.
                    AZ::AzSock::Shutdown(connectionSocket, SD_BOTH);
                    AZ::AzSock::CloseSocket(connectionSocket);
                    BridgeLogInfo("Control channel closed after shutdown request");
                    return;
                }
                newlinePos = pendingLine.find('\n');
            }
        }

        AZ::AzSock::Shutdown(connectionSocket, SD_BOTH);
        AZ::AzSock::CloseSocket(connectionSocket);
        BridgeLogInfo("Control-channel connection closed");
    }

    bool IsaacLabBridgeSystemComponent::HandleControlLine(AZSOCKET connectionSocket, const AZStd::string& line)
    {
        rapidjson::Document message;
        message.Parse(line.c_str());
        if (message.HasParseError() || !message.IsObject())
        {
            // A malformed line is skipped without dropping the connection.
            BridgeLogError("Discarding malformed control message (%zu bytes, parse error at offset %zu)",
                line.size(), message.GetErrorOffset());
            return true;
        }

        const rapidjson::Value::MemberIterator typeMember = message.FindMember("type");
        if (typeMember == message.MemberEnd() || !typeMember->value.IsString())
        {
            BridgeLogError("Discarding control message without a string 'type' field (%zu bytes)",
                line.size());
            return true;
        }
        AZStd::string messageType;
        messageType.assign(typeMember->value.GetString(), typeMember->value.GetStringLength());

        if (messageType == "heartbeat" || messageType == "state_frame")
        {
            // Protocol no-echo rule: the Python client does not drain its receive buffer in the
            // steady state, so echoing heartbeat or state_frame messages would fill the socket
            // buffers and wedge the control channel. Consume them silently.
            BridgeLogInfo("Received '%s' control message (%zu bytes); no reply per protocol",
                messageType.c_str(), line.size());
            return true;
        }

        if (messageType == "handshake_request")
        {
            const char* clientName = "unknown";
            const rapidjson::Value::MemberIterator clientMember = message.FindMember("client");
            if (clientMember != message.MemberEnd() && clientMember->value.IsString())
            {
                clientName = clientMember->value.GetString();
            }
            BridgeLogInfo("Received handshake request from client '%s'", clientName);

            // Protocol 3 handshake: the bridge answers with its OWN protocol version and the
            // mapping versions it can spawn, and rejects (accepted:false + reason) a client whose
            // protocol or requested mapping version it does not implement. Older bridges echoed
            // the requested version and accepted everything, so a mismatched client connected
            // fine and then had every frame dropped by the version gate in SceneStateReceiver.
            AZ::s32 requestedProtocolVersion = 0;
            const bool hasProtocolVersion = ReadInt(message, "protocol_version", requestedProtocolVersion);
            AZ::s32 requestedMappingVersion = 0;
            const bool hasMappingVersion = ReadInt(message, "mapping_version", requestedMappingVersion);

            AZStd::string rejection;
            if (!hasProtocolVersion)
            {
                rejection = AZStd::string::format(
                    "handshake_request carries no integer protocol_version; this bridge implements protocol %d",
                    SupportedProtocolVersion);
            }
            else if (requestedProtocolVersion != SupportedProtocolVersion)
            {
                rejection = AZStd::string::format(
                    "client speaks protocol %d; this bridge implements protocol %d (rebuild the side that is behind)",
                    requestedProtocolVersion, SupportedProtocolVersion);
            }
            else if (hasMappingVersion && !IsSupportedMappingVersion(requestedMappingVersion))
            {
                rejection = AZStd::string::format(
                    "this bridge cannot spawn scene mapping version %d", requestedMappingVersion);
            }
            const bool accepted = rejection.empty();
            if (!accepted)
            {
                BridgeLogError("Rejecting handshake from client '%s': %s", clientName, rejection.c_str());
            }

            rapidjson::StringBuffer buffer;
            rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
            writer.StartObject();
            writer.Key("type");
            writer.String("handshake_response");
            writer.Key("protocol_version");
            writer.Int(SupportedProtocolVersion);
            writer.Key("mapping_versions");
            writer.StartArray();
            for (const AZ::s32 supported : SupportedMappingVersions)
            {
                writer.Int(supported);
            }
            writer.EndArray();
            writer.Key("server");
            writer.String("o3de");
            writer.Key("accepted");
            writer.Bool(accepted);
            if (!accepted)
            {
                writer.Key("reason");
                writer.String(rejection.c_str(), static_cast<rapidjson::SizeType>(rejection.size()));
            }
            writer.EndObject();

            BridgeLogInfo("Sending handshake response (protocol_version=%d, server=o3de, accepted=%s)",
                SupportedProtocolVersion, accepted ? "true" : "false");
            AZStd::string response;
            response.assign(buffer.GetString(), buffer.GetSize());
            response.push_back('\n');
            return SendControlMessage(connectionSocket, response);
        }

        if (messageType == "load_scene")
        {
            // The scene table is parsed here (listener thread) and parked for OnTick, because
            // entities must be created and activated on the main thread. Consumed, never
            // echoed or acknowledged - the Python side does not wait for a reply.
            BridgeLogInfo("Received load_scene message (%zu bytes); parsing the scene table", line.size());
            AZ::s32 mappingVersion = 0;
            if (!ReadInt(message, "mapping_version", mappingVersion) || !IsSupportedMappingVersion(mappingVersion))
            {
                // The handshake already refused unsupported versions; this guards a client
                // that skipped it or sent a different version than it negotiated.
                BridgeLogError("Discarding load_scene message: mapping_version is missing or not one this bridge"
                    " can spawn (the scene stays as it was)");
                return true;
            }
            AZStd::unique_ptr<SceneLoadRequest> request = ParseLoadSceneMessage(message, mappingVersion);
            if (request)
            {
                QueuePendingSceneLoad(AZStd::move(request));
            }
            return true;
        }

        if (messageType == "scene_reset")
        {
            // The Python publisher restarts its frame sequence at 1 after a scene_reset;
            // without clearing the receiver's sequence gate every post-reset frame would
            // read as a sequence regression and be dropped forever. The gate is receiver
            // state owned by the main thread, so the request crosses over as an atomic
            // flag and the next tick applies it. Consumed, never echoed or acknowledged.
            BridgeLogInfo("Received scene_reset control message; the frame-sequence gate clears on the next tick");
            m_sceneResetRequested.store(true);
            return true;
        }

        if (messageType == "set_camera_view")
        {
            // Python-driven viewport framing: the visualizer auto-frames after its first
            // published frame (or any explicit set_camera_view), because task scenes spawn
            // far from the DefaultLevel camera (e.g. the A1 velocity task puts env_0 80 m
            // out). Consumed, never echoed - an echo would bounce back to Python, whose
            // handler forwards it again, ping-ponging forever.
            ApplySetCameraView(message);
            return true;
        }

        if (messageType == "shutdown")
        {
            BridgeLogInfo("Received shutdown request; closing the control channel");
            return false;
        }

        // Unknown control message: echo it back unchanged per the P0 echo-channel contract.
        BridgeLogInfo("Echoing control message of type '%s' (%zu bytes)", messageType.c_str(), line.size());
        AZStd::string echo(line);
        echo.push_back('\n');
        return SendControlMessage(connectionSocket, echo);
    }

    void IsaacLabBridgeSystemComponent::ApplySetCameraView(const rapidjson::Document& document)
    {
        // The message shape mirrors the Python visualizer's set_camera_view: eye and target
        // as 3-element number arrays (meters, Z-up world, matching the published transforms).
        auto readVec3 = [&document](const char* key, AZ::Vector3& out) -> bool {
            auto member = document.FindMember(key);
            if (member == document.MemberEnd() || !member->value.IsArray() || member->value.Size() != 3)
            {
                return false;
            }
            for (rapidjson::SizeType i = 0; i < 3; ++i)
            {
                if (!member->value[i].IsNumber())
                {
                    return false;
                }
            }
            out = AZ::Vector3(
                static_cast<float>(member->value[0].GetDouble()),
                static_cast<float>(member->value[1].GetDouble()),
                static_cast<float>(member->value[2].GetDouble()));
            return true;
        };

        AZ::Vector3 eye, target;
        if (!readVec3("eye", eye) || !readVec3("target", target))
        {
            BridgeLogWarning("Discarding set_camera_view message: 'eye'/'target' must be 3-element number arrays");
            return;
        }

        // Listener thread: entity lookups and transform writes belong to the main thread, so
        // the view is parked and applied by ProcessPendingCameraView on the next tick. Only
        // the newest view matters - an unconsumed older one is simply replaced.
        AZStd::lock_guard<AZStd::mutex> lock(m_pendingCameraViewMutex);
        m_pendingCameraView = CameraView{ eye, target };
    }

    void IsaacLabBridgeSystemComponent::ProcessPendingCameraView()
    {
        AZStd::optional<CameraView> pending;
        {
            AZStd::lock_guard<AZStd::mutex> lock(m_pendingCameraViewMutex);
            pending = AZStd::move(m_pendingCameraView);
            m_pendingCameraView.reset();
        }
        if (!pending)
        {
            return;
        }
        const AZ::Vector3& eye = pending->m_eye;
        const AZ::Vector3& target = pending->m_target;

        // The DefaultLevel camera is named "Camera"; the fly-camera input component reads
        // the world transform back every tick, so an external SetWorldTM sticks (no internal
        // pose state to snap back from). CreateLookAt points the local +Y (camera forward)
        // axis from eye toward target.
        AZ::EntityId cameraId;
        AZ::ComponentApplicationBus::Broadcast(
            &AZ::ComponentApplicationRequests::EnumerateEntities,
            [&cameraId](AZ::Entity* entity)
            {
                if (entity != nullptr && entity->GetName() == "Camera")
                {
                    cameraId = entity->GetId();
                }
            });
        if (!cameraId.IsValid())
        {
            BridgeLogWarning("set_camera_view: no entity named 'Camera' in the level; camera not moved");
            return;
        }

        const AZ::Transform view = AZ::Transform::CreateLookAt(eye, target);
        AZ::TransformBus::Event(cameraId, &AZ::TransformBus::Events::SetWorldTM, view);
        ++m_appliedCameraViews;
        if (m_appliedCameraViews == 1 || m_appliedCameraViews % 300 == 0)
        {
            BridgeLogInfo(
                "Viewport camera moved to eye (%.2f, %.2f, %.2f) looking at (%.2f, %.2f, %.2f) (%llu move(s) applied)",
                eye.GetX(), eye.GetY(), eye.GetZ(), target.GetX(), target.GetY(), target.GetZ(),
                static_cast<unsigned long long>(m_appliedCameraViews));
        }
    }

    bool IsaacLabBridgeSystemComponent::SendControlMessage(AZSOCKET connectionSocket, const AZStd::string& message)
    {
        const char* remainingData = message.c_str();
        AZ::s32 remainingSize = static_cast<AZ::s32>(message.size());
        while (remainingSize > 0)
        {
            const AZ::s32 sent = AZ::AzSock::Send(connectionSocket, remainingData, remainingSize, 0);
            if (AZ::AzSock::SocketErrorOccured(sent))
            {
                BridgeLogError("Control-channel send failed: %s (%d)",
                    AZ::AzSock::GetStringForError(sent), sent);
                return false;
            }
            remainingData += sent;
            remainingSize -= sent;
        }
        return true;
    }

    bool IsaacLabBridgeSystemComponent::FlushQueuedShortcutMessages(AZSOCKET connectionSocket)
    {
        if (!m_inputForwarder.HasQueuedMessages())
        {
            return true;
        }

        // Drain first, then send: the queue is released immediately so the main thread
        // can keep queueing while these lines go out in press order.
        const AZStd::vector<AZStd::string> messages = m_inputForwarder.DrainQueuedMessages();
        for (const AZStd::string& message : messages)
        {
            BridgeLogInfo("Forwarding keyboard shortcut to the control-channel client: %s", message.c_str());
            AZStd::string line(message);
            line.push_back('\n');
            if (!SendControlMessage(connectionSocket, line))
            {
                return false;
            }
        }
        return true;
    }

    void IsaacLabBridgeSystemComponent::DropQueuedShortcutMessages()
    {
        if (!m_inputForwarder.HasQueuedMessages())
        {
            return;
        }

        const AZStd::vector<AZStd::string> messages = m_inputForwarder.DrainQueuedMessages();

        // Warn once per disconnected episode (the flag re-arms when a client connects):
        // a held or repeated key while disconnected must not flood the log.
        if (m_shortcutDropWarned)
        {
            return;
        }
        m_shortcutDropWarned = true;
        BridgeLogWarning("Keyboard shortcut(s) pressed with no control-channel client connected; %zu message(s) dropped",
            messages.size());
    }

    IsaacLabBridgeSystemComponent::SocketWaitResult IsaacLabBridgeSystemComponent::WaitUntilReadableOrStop(AZSOCKET socket)
    {
        AZTIMEVAL timeout;
        timeout.tv_sec = 0;
        timeout.tv_usec = SocketPollMicroseconds;

        const AZ::s32 result = AZ::AzSock::IsRecvPending(socket, &timeout);
        if (result > 0)
        {
            return SocketWaitResult::Readable;
        }
        if (result == 0)
        {
            return SocketWaitResult::Timeout;
        }
        if (m_stopRequested.load())
        {
            // A socket-layer failure during teardown is expected as the connection drops.
            BridgeLogInfo("Socket layer reported %s (%d) on socket %d during stop; treating as stop request",
                AZ::AzSock::GetStringForError(result), result, static_cast<AZ::s32>(socket));
            return SocketWaitResult::StopRequested;
        }
        BridgeLogError("Control-channel socket poll failed on socket %d: %s (%d)",
            static_cast<AZ::s32>(socket), AZ::AzSock::GetStringForError(result), result);
        return SocketWaitResult::Error;
    }

} // namespace IsaacLabBridge
