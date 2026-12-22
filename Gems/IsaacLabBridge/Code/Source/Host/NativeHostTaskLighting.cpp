/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#include <Host/NativeHost.h>

#include <AtomLyIntegration/CommonFeatures/CoreLights/DirectionalLightBus.h>
#include <AtomLyIntegration/CommonFeatures/ImageBasedLights/ImageBasedLightComponentBus.h>
#include <AtomLyIntegration/CommonFeatures/SkyBox/HDRiSkyboxBus.h>
#include <AzCore/Component/ComponentApplicationBus.h>
#include <AzCore/Component/Entity.h>
#include <AzCore/Component/TransformBus.h>
#include <AzCore/JSON/document.h>
#include <AzCore/JSON/stringbuffer.h>
#include <AzCore/JSON/writer.h>
#include <AzCore/Math/Color.h>
#include <AzCore/Math/Quaternion.h>
#include <AzCore/Math/Transform.h>
#include <AzCore/Math/Vector3.h>
#include <AzCore/std/string/conversions.h>

namespace IsaacLabBridge::Host
{
    namespace
    {
        AZ::EntityId FindEntityIdByName(const char* name)
        {
            AZ::EntityId found;
            AZ::ComponentApplicationBus::Broadcast(
                &AZ::ComponentApplicationRequests::EnumerateEntities,
                [&](AZ::Entity* entity)
                {
                    if (entity && entity->GetName() == name)
                    {
                        found = entity->GetId();
                    }
                });
            return found;
        }

        bool ReadRequiredString(const rapidjson::Value& object, const char* key, AZStd::string& value, AZStd::string& error)
        {
            if (!object.HasMember(key) || !object[key].IsString())
            {
                error = AZStd::string("apply_task_lighting descriptor missing string ") + key;
                return false;
            }
            value = object[key].GetString();
            return true;
        }

        bool ReadRequiredFloat(const rapidjson::Value& object, const char* key, float& value, AZStd::string& error)
        {
            if (!object.HasMember(key) || !object[key].IsNumber())
            {
                error = AZStd::string("apply_task_lighting descriptor missing number ") + key;
                return false;
            }
            value = object[key].GetFloat();
            return true;
        }

        bool ReadRequiredBool(const rapidjson::Value& object, const char* key, bool& value, AZStd::string& error)
        {
            if (!object.HasMember(key) || !object[key].IsBool())
            {
                error = AZStd::string("apply_task_lighting descriptor missing bool ") + key;
                return false;
            }
            value = object[key].GetBool();
            return true;
        }

        bool ReadRgb(const rapidjson::Value& object, const char* key, float (&rgb)[3], AZStd::string& error)
        {
            if (!object.HasMember(key) || !object[key].IsArray() || object[key].Size() != 3)
            {
                error = AZStd::string("apply_task_lighting descriptor missing rgb ") + key;
                return false;
            }
            for (rapidjson::SizeType i = 0; i < 3; ++i)
            {
                if (!object[key][i].IsNumber())
                {
                    error = AZStd::string("apply_task_lighting descriptor rgb is not numeric: ") + key;
                    return false;
                }
                rgb[i] = object[key][i].GetFloat();
            }
            return true;
        }

        bool ReadOptionalBool(const rapidjson::Value& object, const char* key, bool defaultValue)
        {
            if (!object.HasMember(key) || !object[key].IsBool())
            {
                return defaultValue;
            }
            return object[key].GetBool();
        }

        bool ReadOptionalQuatXyzw(
            const rapidjson::Value& object, const char* key, float (&xyzw)[4], AZStd::string& error)
        {
            if (!object.HasMember(key))
            {
                return false;
            }
            if (!object[key].IsArray() || object[key].Size() != 4)
            {
                error = AZStd::string("apply_task_lighting descriptor quat must be xyzw ") + key;
                return false;
            }
            for (rapidjson::SizeType i = 0; i < 4; ++i)
            {
                if (!object[key][i].IsNumber())
                {
                    error = AZStd::string("apply_task_lighting descriptor quat is not numeric: ") + key;
                    return false;
                }
                xyzw[i] = object[key][i].GetFloat();
            }
            return true;
        }

        AZStd::string PathForCompare(AZStd::string path)
        {
            AZStd::to_lower(path.begin(), path.end());
            for (char& ch : path)
            {
                if (ch == '\\')
                {
                    ch = '/';
                }
            }
            return path;
        }
    }

    bool NativeHost::ApplyTaskLighting(const AZStd::string& descriptor, AZStd::string& error)
    {
        if (!m_open)
        {
            error = "NativeHost is not open.";
            return false;
        }
        if (!WaitForFinalGenerationReady(error))
        {
            return false;
        }

        rapidjson::Document doc;
        doc.Parse(descriptor.c_str());
        if (doc.HasParseError() || !doc.IsObject())
        {
            error = "apply_task_lighting descriptor must be a JSON object.";
            return false;
        }

        AZStd::string skybox;
        AZStd::string diffuse;
        AZStd::string specular;
        float skyExposure = 0.0f;
        float iblExposure = 0.0f;
        bool sunEnabled = false;
        float sunColor[3] = { 1.0f, 1.0f, 1.0f };
        float sunIntensity = 0.0f;
        bool sunSetRotation = false;
        float sunRotationXyzw[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
        if (!ReadRequiredString(doc, "skybox", skybox, error) ||
            !ReadRequiredString(doc, "diffuse", diffuse, error) ||
            !ReadRequiredString(doc, "specular", specular, error) ||
            !ReadRequiredFloat(doc, "sky_exposure", skyExposure, error) ||
            !ReadRequiredFloat(doc, "ibl_exposure", iblExposure, error) ||
            !ReadRequiredBool(doc, "sun_enabled", sunEnabled, error) ||
            !ReadRgb(doc, "sun_color", sunColor, error) ||
            !ReadRequiredFloat(doc, "sun_intensity", sunIntensity, error))
        {
            return false;
        }
        sunSetRotation = ReadOptionalBool(doc, "sun_set_rotation", false);
        if (sunSetRotation && !ReadOptionalQuatXyzw(doc, "sun_rotation_xyzw", sunRotationXyzw, error))
        {
            if (error.empty())
            {
                error = "apply_task_lighting descriptor missing quat sun_rotation_xyzw";
            }
            return false;
        }
        if (skybox.empty() || diffuse.empty() || specular.empty())
        {
            error = "apply_task_lighting requires non-empty skybox/diffuse/specular product paths.";
            return false;
        }

        const AZ::EntityId skyId = FindEntityIdByName("Global Sky");
        const AZ::EntityId sunId = FindEntityIdByName("Sun");
        if (!skyId.IsValid())
        {
            error = "IsaacLabEmpty Global Sky entity was not found.";
            return false;
        }
        if (!sunId.IsValid())
        {
            error = "IsaacLabEmpty Sun entity was not found.";
            return false;
        }

        AZ::Render::HDRiSkyboxRequestBus::Event(
            skyId, &AZ::Render::HDRiSkyboxRequests::SetCubemapAssetPath, skybox);
        AZ::Render::HDRiSkyboxRequestBus::Event(
            skyId, &AZ::Render::HDRiSkyboxRequests::SetExposure, skyExposure);

        AZ::Render::ImageBasedLightComponentRequestBus::Event(
            skyId, &AZ::Render::ImageBasedLightComponentRequests::SetDiffuseImageAssetPath, diffuse);
        AZ::Render::ImageBasedLightComponentRequestBus::Event(
            skyId, &AZ::Render::ImageBasedLightComponentRequests::SetSpecularImageAssetPath, specular);
        AZ::Render::ImageBasedLightComponentRequestBus::Event(
            skyId, &AZ::Render::ImageBasedLightComponentRequests::SetExposure, iblExposure);

        const AZ::Color color(sunColor[0], sunColor[1], sunColor[2], 1.0f);
        AZ::Render::DirectionalLightRequestBus::Event(
            sunId, &AZ::Render::DirectionalLightRequests::SetColor, color);
        AZ::Render::DirectionalLightRequestBus::Event(
            sunId, static_cast<void (AZ::Render::DirectionalLightRequests::*)(float)>(
                       &AZ::Render::DirectionalLightRequests::SetIntensity),
            sunEnabled ? sunIntensity : 0.0f);

        if (sunSetRotation)
        {
            const AZ::Quaternion rotation(
                sunRotationXyzw[0], sunRotationXyzw[1], sunRotationXyzw[2], sunRotationXyzw[3]);
            AZ::TransformBus::Event(sunId, &AZ::TransformBus::Events::SetWorldRotationQuaternion, rotation);
        }

        AZStd::string liveSky;
        AZ::Render::HDRiSkyboxRequestBus::EventResult(
            liveSky, skyId, &AZ::Render::HDRiSkyboxRequests::GetCubemapAssetPath);
        if (PathForCompare(liveSky).find(PathForCompare(skybox)) == AZStd::string::npos &&
            PathForCompare(skybox).find(PathForCompare(liveSky)) == AZStd::string::npos)
        {
            error = "HDRiSkybox did not accept skybox path " + skybox + " (live=" + liveSky + ")";
            return false;
        }

        m_taskLightingDescriptor = descriptor;
        return true;
    }

    bool NativeHost::GetTaskLighting(AZStd::string& result, AZStd::string& error) const
    {
        if (!m_open)
        {
            error = "NativeHost is not open.";
            return false;
        }
        const AZ::EntityId skyId = FindEntityIdByName("Global Sky");
        const AZ::EntityId sunId = FindEntityIdByName("Sun");
        if (!skyId.IsValid() || !sunId.IsValid())
        {
            error = "IsaacLabEmpty Global Sky or Sun entity was not found.";
            return false;
        }

        AZStd::string skybox;
        AZStd::string diffuse;
        AZStd::string specular;
        float skyExposure = 0.0f;
        float iblExposure = 0.0f;
        float sunIntensity = 0.0f;
        AZ::Color sunColor = AZ::Color::CreateOne();
        AZ::Render::HDRiSkyboxRequestBus::EventResult(
            skybox, skyId, &AZ::Render::HDRiSkyboxRequests::GetCubemapAssetPath);
        AZ::Render::HDRiSkyboxRequestBus::EventResult(
            skyExposure, skyId, &AZ::Render::HDRiSkyboxRequests::GetExposure);
        AZ::Render::ImageBasedLightComponentRequestBus::EventResult(
            diffuse, skyId, &AZ::Render::ImageBasedLightComponentRequests::GetDiffuseImageAssetPath);
        AZ::Render::ImageBasedLightComponentRequestBus::EventResult(
            specular, skyId, &AZ::Render::ImageBasedLightComponentRequests::GetSpecularImageAssetPath);
        AZ::Render::ImageBasedLightComponentRequestBus::EventResult(
            iblExposure, skyId, &AZ::Render::ImageBasedLightComponentRequests::GetExposure);
        AZ::Render::DirectionalLightRequestBus::EventResult(
            sunIntensity, sunId, &AZ::Render::DirectionalLightRequests::GetIntensity);
        AZ::Render::DirectionalLightRequestBus::EventResult(
            sunColor, sunId, &AZ::Render::DirectionalLightRequests::GetColor);

        AZ::Transform sunWorld = AZ::Transform::CreateIdentity();
        AZ::TransformBus::EventResult(sunWorld, sunId, &AZ::TransformBus::Events::GetWorldTM);
        const AZ::Quaternion sunRotation = sunWorld.GetRotation();
        const AZ::Vector3 sunDirection = sunWorld.GetBasisY();

        rapidjson::StringBuffer buffer;
        rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
        writer.StartObject();
        writer.Key("skybox");
        writer.String(skybox.c_str());
        writer.Key("diffuse");
        writer.String(diffuse.c_str());
        writer.Key("specular");
        writer.String(specular.c_str());
        writer.Key("sky_exposure");
        writer.Double(skyExposure);
        writer.Key("ibl_exposure");
        writer.Double(iblExposure);
        writer.Key("sun_intensity");
        writer.Double(sunIntensity);
        writer.Key("sun_enabled");
        writer.Bool(sunIntensity > 0.0f);
        writer.Key("sun_color");
        writer.StartArray();
        writer.Double(sunColor.GetR());
        writer.Double(sunColor.GetG());
        writer.Double(sunColor.GetB());
        writer.EndArray();
        writer.Key("sun_rotation_xyzw");
        writer.StartArray();
        writer.Double(sunRotation.GetX());
        writer.Double(sunRotation.GetY());
        writer.Double(sunRotation.GetZ());
        writer.Double(sunRotation.GetW());
        writer.EndArray();
        writer.Key("sun_world_direction");
        writer.StartArray();
        writer.Double(sunDirection.GetX());
        writer.Double(sunDirection.GetY());
        writer.Double(sunDirection.GetZ());
        writer.EndArray();
        writer.Key("applied_descriptor");
        writer.String(m_taskLightingDescriptor.c_str());
        writer.EndObject();
        result = buffer.GetString();
        return true;
    }
}
