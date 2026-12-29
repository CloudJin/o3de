/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#include <AzCore/UnitTest/TestTypes.h>
#include <AzCore/Console/IConsole.h>
#include <AzCore/Console/Console.h>
#include <AzCore/Name/NameDictionary.h>
#include <AzCore/Console/IConsole.h>
#include <AzCore/Math/MatrixUtils.h>
#include <AzFramework/Visibility/OctreeSystemComponent.h>
#include <random>

using namespace AzFramework;

namespace UnitTest
{
    class OctreeTests
        : public LeakDetectionFixture
    {
    public:
        void SetUp() override
        { 
            m_console = aznew AZ::Console();
            AZ::Interface<AZ::IConsole>::Register(m_console);
            m_console->LinkDeferredFunctors(AZ::ConsoleFunctorBase::GetDeferredHead());

            m_console->GetCvarValue("bg_octreeNodeMaxEntries", m_savedMaxEntries);
            m_console->GetCvarValue("bg_octreeNodeMinEntries", m_savedMinEntries);
            m_console->GetCvarValue("bg_octreeMaxWorldExtents", m_savedBounds);

            // To ease unit testing, configure the octreeSystemComponent to only allow one entry per node
            m_console->PerformCommand("bg_octreeNodeMaxEntries 1");
            m_console->PerformCommand("bg_octreeNodeMinEntries 1");
            m_console->PerformCommand("bg_octreeMaxWorldExtents 1"); // Create a -1,-1,-1 to 1,1,1 world volume

            if (!AZ::NameDictionary::IsReady())
            {
                AZ::NameDictionary::Create();
            }
            m_octreeSystemComponent = new OctreeSystemComponent;
            IVisibilityScene* visScene = m_octreeSystemComponent->CreateVisibilityScene(AZ::Name("OctreeUnitTestScene"));
            m_octreeScene = azdynamic_cast<OctreeScene*>(visScene);
        }

        void TearDown() override
        {
            //Restore octreeSystemComponent cvars for any future tests or benchmarks that might get executed
            AZStd::string commandString;
            commandString.format("bg_octreeNodeMaxEntries %u", m_savedMaxEntries);
            m_console->PerformCommand(commandString.c_str());
            commandString.format("bg_octreeNodeMinEntries %u", m_savedMinEntries);
            m_console->PerformCommand(commandString.c_str());
            commandString.format("bg_octreeMaxWorldExtents %f", m_savedBounds);
            m_console->PerformCommand(commandString.c_str());

            m_octreeSystemComponent->DestroyVisibilityScene(m_octreeScene);
            delete m_octreeSystemComponent;
            m_octreeSystemComponent = nullptr;

            AZ::NameDictionary::Destroy();

            AZ::Interface<AZ::IConsole>::Unregister(m_console);
            delete m_console;
            m_console = nullptr;
        }

        OctreeSystemComponent* m_octreeSystemComponent = nullptr;
        OctreeScene* m_octreeScene = nullptr;
        uint32_t m_savedMaxEntries = 0;
        uint32_t m_savedMinEntries = 0;
        float m_savedBounds = 0.0f;
        AZ::Console* m_console;
    };

    void ValidateEntryCountEqualsExpectedCount(const IVisibilityScene* visScene, uint32_t expectedEntryCount)
    {
        // InsertOrUpdateEntry assumes that updating an existing entry won't change the count
        // so it doesn't modify the counter used by GetEntryCount.
        // If an entry is removed from the octree as an unintended side effect of updating an existing entry,
        // GetEntryCount can't be relied upon to report the actual entry count.
        // So manually count the entries when using the entry count for validation.
        size_t manualEntryCount = 0;
        visScene->EnumerateNoCull([&manualEntryCount](const AzFramework::IVisibilityScene::NodeData& nodeData) { manualEntryCount += nodeData.m_entries.size(); });

        EXPECT_EQ(manualEntryCount, expectedEntryCount);
        EXPECT_EQ(visScene->GetEntryCount(), expectedEntryCount);
    }

    TEST_F(OctreeTests, InsertDeleteSingleEntry)
    {
        AzFramework::VisibilityEntry visEntry;
        visEntry.m_boundingVolume = AZ::Aabb::CreateFromMinMax(AZ::Vector3::CreateZero(), AZ::Vector3::CreateOne());

        m_octreeScene->InsertOrUpdateEntry(visEntry);
        EXPECT_TRUE(visEntry.m_internalNode != nullptr);
        EXPECT_TRUE(visEntry.m_internalNodeIndex == 0);
        ValidateEntryCountEqualsExpectedCount(m_octreeScene, 1);

        m_octreeScene->RemoveEntry(visEntry);
        EXPECT_TRUE(visEntry.m_internalNode == nullptr);
        ValidateEntryCountEqualsExpectedCount(m_octreeScene, 0);

        EXPECT_TRUE(true); //TEST
    }

    TEST_F(OctreeTests, InsertDeleteSplitMerge)
    {
        AzFramework::VisibilityEntry visEntry[3];
        visEntry[0].m_boundingVolume = AZ::Aabb::CreateFromMinMax(AZ::Vector3(-0.9f), AZ::Vector3(-0.6f));
        visEntry[1].m_boundingVolume = AZ::Aabb::CreateFromMinMax(AZ::Vector3( 0.1f), AZ::Vector3( 0.4f));
        visEntry[2].m_boundingVolume = AZ::Aabb::CreateFromMinMax(AZ::Vector3( 0.6f), AZ::Vector3( 0.9f));

        m_octreeScene->InsertOrUpdateEntry(visEntry[0]);
        EXPECT_TRUE(visEntry[0].m_internalNode != nullptr);
        EXPECT_TRUE(visEntry[0].m_internalNodeIndex == 0);
        ValidateEntryCountEqualsExpectedCount(m_octreeScene, 1);
        EXPECT_TRUE(m_octreeScene->GetNodeCount() == 1);

        m_octreeScene->InsertOrUpdateEntry(visEntry[1]); // This should force a split of the root node
        EXPECT_TRUE(visEntry[1].m_internalNode != nullptr);
        EXPECT_TRUE(visEntry[1].m_internalNodeIndex == 0);
        ValidateEntryCountEqualsExpectedCount(m_octreeScene, 2);
        EXPECT_TRUE(m_octreeScene->GetNodeCount() == 1 + m_octreeScene->GetChildNodeCount());

        m_octreeScene->InsertOrUpdateEntry(visEntry[2]); // This should force a split of the roots +/+/+ child node
        EXPECT_TRUE(visEntry[2].m_internalNode != nullptr);
        EXPECT_TRUE(visEntry[2].m_internalNodeIndex == 0);
        ValidateEntryCountEqualsExpectedCount(m_octreeScene, 3);
        EXPECT_TRUE(m_octreeScene->GetNodeCount() == 1 + (2 * m_octreeScene->GetChildNodeCount()));

        m_octreeScene->RemoveEntry(visEntry[2]);
        EXPECT_TRUE(visEntry[2].m_internalNode == nullptr);
        ValidateEntryCountEqualsExpectedCount(m_octreeScene, 2);
        EXPECT_TRUE(m_octreeScene->GetNodeCount() == 1 + m_octreeScene->GetChildNodeCount());

        m_octreeScene->RemoveEntry(visEntry[1]);
        EXPECT_TRUE(visEntry[1].m_internalNode == nullptr);
        ValidateEntryCountEqualsExpectedCount(m_octreeScene, 1);
        EXPECT_TRUE(m_octreeScene->GetNodeCount() == 1);

        m_octreeScene->RemoveEntry(visEntry[0]);
        EXPECT_TRUE(visEntry[0].m_internalNode == nullptr);
        ValidateEntryCountEqualsExpectedCount(m_octreeScene, 0);
    }

    TEST_F(OctreeTests, UpdateSingleEntry)
    {
        AzFramework::VisibilityEntry visEntry;
        visEntry.m_boundingVolume = AZ::Aabb::CreateFromMinMax(AZ::Vector3::CreateZero(), AZ::Vector3::CreateOne());

        m_octreeScene->InsertOrUpdateEntry(visEntry);
        EXPECT_TRUE(visEntry.m_internalNode != nullptr);
        EXPECT_TRUE(visEntry.m_internalNodeIndex == 0);
        ValidateEntryCountEqualsExpectedCount(m_octreeScene, 1);
        EXPECT_TRUE(m_octreeScene->GetNodeCount() == 1);

        visEntry.m_boundingVolume = AZ::Aabb::CreateFromMinMax(AZ::Vector3(-0.5f), AZ::Vector3(0.5f));
        m_octreeScene->InsertOrUpdateEntry(visEntry);
        EXPECT_TRUE(visEntry.m_internalNode != nullptr);
        EXPECT_TRUE(visEntry.m_internalNodeIndex == 0);
        ValidateEntryCountEqualsExpectedCount(m_octreeScene, 1);
        EXPECT_TRUE(m_octreeScene->GetNodeCount() == 1);

        m_octreeScene->RemoveEntry(visEntry);
        EXPECT_TRUE(visEntry.m_internalNode == nullptr);
        ValidateEntryCountEqualsExpectedCount(m_octreeScene, 0);
        EXPECT_TRUE(m_octreeScene->GetNodeCount() == 1);
    }

    TEST_F(OctreeTests, UpdateSplitMerge)
    {
        AzFramework::VisibilityEntry visEntry[3];
        visEntry[0].m_boundingVolume = AZ::Aabb::CreateFromMinMax(AZ::Vector3(-0.9f), AZ::Vector3(-0.6f));
        visEntry[1].m_boundingVolume = AZ::Aabb::CreateFromMinMax(AZ::Vector3( 0.1f), AZ::Vector3( 0.4f));
        visEntry[2].m_boundingVolume = AZ::Aabb::CreateFromMinMax(AZ::Vector3( 0.6f), AZ::Vector3( 0.9f));

        m_octreeScene->InsertOrUpdateEntry(visEntry[0]);
        EXPECT_TRUE(visEntry[0].m_internalNode != nullptr);
        EXPECT_TRUE(visEntry[0].m_internalNodeIndex == 0);
        ValidateEntryCountEqualsExpectedCount(m_octreeScene, 1);
        EXPECT_TRUE(m_octreeScene->GetNodeCount() == 1);

        m_octreeScene->InsertOrUpdateEntry(visEntry[1]); // This should force a split of the root node
        EXPECT_TRUE(visEntry[1].m_internalNode != nullptr);
        EXPECT_TRUE(visEntry[1].m_internalNodeIndex == 0);
        ValidateEntryCountEqualsExpectedCount(m_octreeScene, 2);
        EXPECT_TRUE(m_octreeScene->GetNodeCount() == 1 + m_octreeScene->GetChildNodeCount());

        m_octreeScene->InsertOrUpdateEntry(visEntry[2]); // This should force a split of the roots +/+/+ child node
        EXPECT_TRUE(visEntry[2].m_internalNode != nullptr);
        EXPECT_TRUE(visEntry[2].m_internalNodeIndex == 0);
        ValidateEntryCountEqualsExpectedCount(m_octreeScene, 3);
        EXPECT_TRUE(m_octreeScene->GetNodeCount() == 1 + (2 * m_octreeScene->GetChildNodeCount()));

        visEntry[1].m_boundingVolume = AZ::Aabb::CreateFromMinMax(AZ::Vector3(-0.9f), AZ::Vector3(-0.6f));
        visEntry[2].m_boundingVolume = AZ::Aabb::CreateFromMinMax(AZ::Vector3( 0.1f), AZ::Vector3( 0.4f));
        visEntry[0].m_boundingVolume = AZ::Aabb::CreateFromMinMax(AZ::Vector3( 0.6f), AZ::Vector3( 0.9f));
        m_octreeScene->InsertOrUpdateEntry(visEntry[0]);
        m_octreeScene->InsertOrUpdateEntry(visEntry[1]);
        m_octreeScene->InsertOrUpdateEntry(visEntry[2]);
        ValidateEntryCountEqualsExpectedCount(m_octreeScene, 3);
        EXPECT_TRUE(m_octreeScene->GetNodeCount() == 1 + (2 * m_octreeScene->GetChildNodeCount()));

        m_octreeScene->RemoveEntry(visEntry[2]);
        EXPECT_TRUE(visEntry[2].m_internalNode == nullptr);
        ValidateEntryCountEqualsExpectedCount(m_octreeScene, 2);
        EXPECT_TRUE(m_octreeScene->GetNodeCount() == 1 + m_octreeScene->GetChildNodeCount());

        m_octreeScene->RemoveEntry(visEntry[1]);
        EXPECT_TRUE(visEntry[1].m_internalNode == nullptr);
        ValidateEntryCountEqualsExpectedCount(m_octreeScene, 1);
        EXPECT_TRUE(m_octreeScene->GetNodeCount() == 1);

        m_octreeScene->RemoveEntry(visEntry[0]);
        EXPECT_TRUE(visEntry[0].m_internalNode == nullptr);
        ValidateEntryCountEqualsExpectedCount(m_octreeScene, 0);
        EXPECT_TRUE(m_octreeScene->GetNodeCount() == 1);
    }

    void AppendEntries(AZStd::vector<VisibilityEntry*>& gatheredEntries, const AzFramework::IVisibilityScene::NodeData& nodeData)
    {
        gatheredEntries.insert(gatheredEntries.end(), nodeData.m_entries.begin(), nodeData.m_entries.end());
    }

    template <typename BoundType>
    void EnumerateSingleEntryHelper(IVisibilityScene* visScene, const BoundType& bounds)
    {
        AzFramework::VisibilityEntry visEntry;
        visEntry.m_boundingVolume = AZ::Aabb::CreateFromMinMax(AZ::Vector3::CreateZero(), AZ::Vector3::CreateOne());

        AZStd::vector<VisibilityEntry*> gatheredEntries;
        visScene->Enumerate(bounds, [&gatheredEntries](const AzFramework::IVisibilityScene::NodeData& nodeData) { AppendEntries(gatheredEntries, nodeData); });
        EXPECT_TRUE(gatheredEntries.empty());

        visScene->InsertOrUpdateEntry(visEntry);
        visScene->Enumerate(bounds, [&gatheredEntries](const AzFramework::IVisibilityScene::NodeData& nodeData) { AppendEntries(gatheredEntries, nodeData); });
        EXPECT_TRUE(gatheredEntries.size() == 1);
        EXPECT_TRUE(gatheredEntries[0] == &visEntry);

        visEntry.m_boundingVolume = AZ::Aabb::CreateFromMinMax(AZ::Vector3(-0.5f), AZ::Vector3(0.5f));
        visScene->InsertOrUpdateEntry(visEntry);
        gatheredEntries.clear();
        visScene->Enumerate(bounds, [&gatheredEntries](const AzFramework::IVisibilityScene::NodeData& nodeData) { AppendEntries(gatheredEntries, nodeData); });
        EXPECT_TRUE(gatheredEntries.size() == 1);
        EXPECT_TRUE(gatheredEntries[0] == &visEntry);

        visScene->RemoveEntry(visEntry);
        gatheredEntries.clear();
        visScene->Enumerate(bounds, [&gatheredEntries](const AzFramework::IVisibilityScene::NodeData& nodeData) { AppendEntries(gatheredEntries, nodeData); });
        EXPECT_TRUE(gatheredEntries.empty());
    }

    TEST_F(OctreeTests, EnumerateSphereSingleEntry)
    {
        AZ::Sphere bounds = AZ::Sphere::CreateUnitSphere();
        EnumerateSingleEntryHelper(m_octreeScene, bounds);
    }

    TEST_F(OctreeTests, EnumerateAabbSingleEntry)
    {
        AZ::Aabb bounds = AZ::Aabb::CreateFromMinMax(AZ::Vector3(-1.0f), AZ::Vector3(1.0f));
        EnumerateSingleEntryHelper(m_octreeScene, bounds);
    }

    TEST_F(OctreeTests, EnumerateFrustumSingleEntry)
    {
        AZ::Vector3 frustumOrigin = AZ::Vector3(0.0f, -2.0f, 0.0f);
        AZ::Quaternion frustumDirection = AZ::Quaternion::CreateIdentity();
        AZ::Transform frustumTransform = AZ::Transform::CreateFromQuaternionAndTranslation(frustumDirection, frustumOrigin);
        AZ::Frustum bounds = AZ::Frustum(AZ::ViewFrustumAttributes(frustumTransform, 1.0f, 2.0f * atanf(0.5f), 1.0f, 3.0f));
        EnumerateSingleEntryHelper(m_octreeScene, bounds);
    }

    // bound1 should cover the entire spatial hash
    // bound2 should not cross into the positive Y-axis
    // bound3 should only intersect the region inside 0.6, 0.6, 0.6 to 0.9, 0.9, 0.9
    template <typename BoundType>
    void EnumerateMultipleEntriesHelper(IVisibilityScene* visScene, const BoundType& bound1, const BoundType& bound2, const BoundType& bound3)
    {
        AZStd::vector<VisibilityEntry*> gatheredEntries;

        AzFramework::VisibilityEntry visEntry[3];
        visEntry[0].m_boundingVolume = AZ::Aabb::CreateFromMinMax(AZ::Vector3(-0.9f), AZ::Vector3(-0.6f));
        visEntry[1].m_boundingVolume = AZ::Aabb::CreateFromMinMax(AZ::Vector3( 0.1f), AZ::Vector3( 0.4f));
        visEntry[2].m_boundingVolume = AZ::Aabb::CreateFromMinMax(AZ::Vector3( 0.6f), AZ::Vector3( 0.9f));

        visScene->InsertOrUpdateEntry(visEntry[0]);
        visScene->InsertOrUpdateEntry(visEntry[1]);
        visScene->InsertOrUpdateEntry(visEntry[2]);

        gatheredEntries.clear();
        visScene->Enumerate(bound1, [&gatheredEntries](const AzFramework::IVisibilityScene::NodeData& nodeData) { AppendEntries(gatheredEntries, nodeData); });
        EXPECT_TRUE(gatheredEntries.size() == 3);

        gatheredEntries.clear();
        visScene->Enumerate(bound2, [&gatheredEntries](const AzFramework::IVisibilityScene::NodeData& nodeData) { AppendEntries(gatheredEntries, nodeData); });
        EXPECT_TRUE(gatheredEntries.size() == 1);
        EXPECT_TRUE(gatheredEntries[0] == &(visEntry[0]));

        gatheredEntries.clear();
        visScene->Enumerate(bound3, [&gatheredEntries](const AzFramework::IVisibilityScene::NodeData& nodeData) { AppendEntries(gatheredEntries, nodeData); });
        EXPECT_TRUE(gatheredEntries.size() == 1);
        EXPECT_TRUE(gatheredEntries[0] == &(visEntry[2]));

        visEntry[1].m_boundingVolume = AZ::Aabb::CreateFromMinMax(AZ::Vector3(-0.9f), AZ::Vector3(-0.6f));
        visEntry[2].m_boundingVolume = AZ::Aabb::CreateFromMinMax(AZ::Vector3( 0.1f), AZ::Vector3( 0.4f));
        visEntry[0].m_boundingVolume = AZ::Aabb::CreateFromMinMax(AZ::Vector3( 0.6f), AZ::Vector3( 0.9f));
        visScene->InsertOrUpdateEntry(visEntry[0]);
        visScene->InsertOrUpdateEntry(visEntry[1]);
        visScene->InsertOrUpdateEntry(visEntry[2]);

        gatheredEntries.clear();
        visScene->Enumerate(bound1, [&gatheredEntries](const AzFramework::IVisibilityScene::NodeData& nodeData) { AppendEntries(gatheredEntries, nodeData); });
        EXPECT_TRUE(gatheredEntries.size() == 3);

        gatheredEntries.clear();
        visScene->Enumerate(bound2, [&gatheredEntries](const AzFramework::IVisibilityScene::NodeData& nodeData) { AppendEntries(gatheredEntries, nodeData); });
        EXPECT_TRUE(gatheredEntries.size() == 1);
        EXPECT_TRUE(gatheredEntries[0] == &(visEntry[1]));

        gatheredEntries.clear();
        visScene->Enumerate(bound3, [&gatheredEntries](const AzFramework::IVisibilityScene::NodeData& nodeData) { AppendEntries(gatheredEntries, nodeData); });
        EXPECT_TRUE(gatheredEntries.size() == 1);
        EXPECT_TRUE(gatheredEntries[0] == &(visEntry[0]));

        visScene->RemoveEntry(visEntry[0]);
        visScene->RemoveEntry(visEntry[1]);
        visScene->RemoveEntry(visEntry[2]);
        gatheredEntries.clear();
        visScene->Enumerate(bound1, [&gatheredEntries](const AzFramework::IVisibilityScene::NodeData& nodeData) { AppendEntries(gatheredEntries, nodeData); });
        EXPECT_TRUE(gatheredEntries.empty());
    }

    TEST_F(OctreeTests, EnumerateSphereMultipleEntries)
    {
        AZ::Sphere bound1 = AZ::Sphere::CreateUnitSphere();
        AZ::Sphere bound2 = AZ::Sphere(AZ::Vector3(-0.5f), 0.5f);
        AZ::Sphere bound3 = AZ::Sphere(AZ::Vector3(0.75f), 0.2f);
        EnumerateMultipleEntriesHelper(m_octreeScene, bound1, bound2, bound3);
    }

    TEST_F(OctreeTests, EnumerateAabbMultipleEntries)
    {
        AZ::Aabb bound1 = AZ::Aabb::CreateFromMinMax(AZ::Vector3(-1.0f), AZ::Vector3( 1.0f));
        AZ::Aabb bound2 = AZ::Aabb::CreateFromMinMax(AZ::Vector3(-1.0f), AZ::Vector3(-0.5f));
        AZ::Aabb bound3 = AZ::Aabb::CreateFromMinMax(AZ::Vector3( 0.6f), AZ::Vector3( 0.9f));
        EnumerateMultipleEntriesHelper(m_octreeScene, bound1, bound2, bound3);
    }

    TEST_F(OctreeTests, EnumerateFrustumMultipleEntries)
    {
        AZ::Vector3 frustumOrigin = AZ::Vector3(0.0f, -2.0f, 0.0f);
        AZ::Quaternion frustumDirection = AZ::Quaternion::CreateIdentity();
        AZ::Transform frustumTransform = AZ::Transform::CreateFromQuaternionAndTranslation(frustumDirection, frustumOrigin);
        AZ::Frustum bound1 = AZ::Frustum(AZ::ViewFrustumAttributes(frustumTransform, 1.0f, 2.0f * atanf(0.5f), 1.0f, 3.0f));
        AZ::Frustum bound2 = AZ::Frustum(AZ::ViewFrustumAttributes(frustumTransform, 1.0f, 2.0f * atanf(0.5f), 1.0f, 2.0f));
        AZ::Frustum bound3 = AZ::Frustum(AZ::ViewFrustumAttributes(frustumTransform, 1.0f, 2.0f * atanf(0.5f), 2.6f, 2.9f));
        EnumerateMultipleEntriesHelper(m_octreeScene, bound1, bound2, bound3);
    }

    TEST_F(OctreeTests, InsertOrUpdateEntry_OverFillRootNodeWithLargeEntries_EntriesAreNotLost)
    {
        // Validate that the octree works if you exceed the max entry count with large entries,
        // which will overfill the root node since they can't be distributed to child nodes

        // Get the max extents and entries-per-node for the octree
        AZ::IConsole* console = AZ::Interface<AZ::IConsole>::Get();
        EXPECT_TRUE(console);

        float maxExtents = 0.0f;
        AZ::GetValueResult getCvarResult = console->GetCvarValue("bg_octreeMaxWorldExtents", maxExtents);
        EXPECT_EQ(getCvarResult, AZ::GetValueResult::Success);

        uint32_t maxEntriesPerNode = 0;
        getCvarResult = console->GetCvarValue("bg_octreeNodeMaxEntries", maxEntriesPerNode);
        EXPECT_EQ(getCvarResult, AZ::GetValueResult::Success);

        // Create root entries that would exceed the size of the root node
        AZ::Aabb exceedMaxExtents = AZ::Aabb::CreateFromMinMax(AZ::Vector3(-maxExtents - 1.0f), AZ::Vector3(maxExtents + 1.0f));
        uint32_t exceedMaxEntriesPerNode = maxEntriesPerNode + 1;

        AzFramework::VisibilityEntry visEntry;
        visEntry.m_boundingVolume = exceedMaxExtents;
        AZStd::vector<AzFramework::VisibilityEntry> visEntries(exceedMaxEntriesPerNode, visEntry);

        // Insert them all into the scene
        for (AzFramework::VisibilityEntry& entry : visEntries)
        {
            m_octreeScene->InsertOrUpdateEntry(entry);
        }

        // Expect all the entries to be in the scene
        ValidateEntryCountEqualsExpectedCount(m_octreeScene, static_cast<uint32_t>(visEntries.size()));

        // Update them, without making any actual changes
        for (AzFramework::VisibilityEntry& entry : visEntries)
        {
            m_octreeScene->InsertOrUpdateEntry(entry);
        }

        // Expect all the entries to be in the scene
        ValidateEntryCountEqualsExpectedCount(m_octreeScene, static_cast<uint32_t>(visEntries.size()));
    }

    TEST_F(OctreeTests, ExcludeFrustumTest)
    {
        // This test is made to be similar to EnumerateMultipleEntriesHelper, however needs to be
        // separate due to a different function signature. 

        AZStd::vector<VisibilityEntry*> gatheredEntries;
        auto gatherEntries = [&](const AzFramework::IVisibilityScene::NodeData& nodeData)
        {
            AppendEntries(gatheredEntries, nodeData);
        };

        AzFramework::VisibilityEntry visEntry[3];
        visEntry[0].m_boundingVolume = AZ::Aabb::CreateFromMinMax(AZ::Vector3(-0.9f), AZ::Vector3(-0.6f));
        visEntry[1].m_boundingVolume = AZ::Aabb::CreateFromMinMax(AZ::Vector3(0.1f), AZ::Vector3(0.4f));
        visEntry[2].m_boundingVolume = AZ::Aabb::CreateFromMinMax(AZ::Vector3(0.6f), AZ::Vector3(0.9f));

        m_octreeScene->InsertOrUpdateEntry(visEntry[0]);
        m_octreeScene->InsertOrUpdateEntry(visEntry[1]);
        m_octreeScene->InsertOrUpdateEntry(visEntry[2]);

        {
            // Covers entire -1 to 1 region of the octree
            AZ::Vector3 frustumOrigin = AZ::Vector3(0.0f, -2.0f, 0.0f);
            AZ::Quaternion frustumDirection = AZ::Quaternion::CreateIdentity();
            AZ::Transform frustumTransform = AZ::Transform::CreateFromQuaternionAndTranslation(frustumDirection, frustumOrigin);
            AZ::Frustum include = AZ::Frustum(AZ::ViewFrustumAttributes(frustumTransform, 1.0f, 2.0f * atanf(2.0f), 1.0f, 5.0f));
            AZ::Frustum exclude = AZ::Frustum(AZ::ViewFrustumAttributes(frustumTransform, 1.0f, 2.0f * atanf(0.5f), 3.0f, 5.0f));

            m_octreeScene->Enumerate(include, exclude, gatherEntries);
            EXPECT_EQ(gatheredEntries.size(), 3);
            gatheredEntries.clear();
        }

        {
            // Covers only on -y side
            AZ::Vector3 frustumOrigin = AZ::Vector3(0.0f, -2.0f, 0.0f);
            AZ::Quaternion frustumDirection = AZ::Quaternion::CreateIdentity();
            AZ::Transform frustumTransform = AZ::Transform::CreateFromQuaternionAndTranslation(frustumDirection, frustumOrigin);
            AZ::Frustum include = AZ::Frustum(AZ::ViewFrustumAttributes(frustumTransform, 1.0f, 2.0f * atanf(2.0f), 1.0f, 5.0f));
            AZ::Frustum exclude = AZ::Frustum(AZ::ViewFrustumAttributes(frustumTransform, 1.0f, 2.0f * atanf(0.5f), 2.0f, 5.0f));

            m_octreeScene->Enumerate(include, exclude, gatherEntries);
            EXPECT_EQ(gatheredEntries.size(), 1);
            gatheredEntries.clear();
        }

        {
            // Entire world inside exclusion frustum
            AZ::Vector3 frustumOrigin = AZ::Vector3(0.0f, -2.0f, 0.0f);
            AZ::Quaternion frustumDirection = AZ::Quaternion::CreateIdentity();
            AZ::Transform frustumTransform = AZ::Transform::CreateFromQuaternionAndTranslation(frustumDirection, frustumOrigin);
            AZ::Frustum include = AZ::Frustum(AZ::ViewFrustumAttributes(frustumTransform, 1.0f, 2.0f * atanf(2.0f), 1.0f, 5.0f));
            AZ::Frustum exclude = AZ::Frustum(AZ::ViewFrustumAttributes(frustumTransform, 1.0f, 2.0f * atanf(1.0f), 0.5f, 4.0f));

            m_octreeScene->Enumerate(include, exclude, gatherEntries);
            EXPECT_EQ(gatheredEntries.size(), 0);
            gatheredEntries.clear();
        }

    }

    void RecreateSceneWithRuntimeOctreeCvars(OctreeTests& testFixture)
    {
        testFixture.m_console->PerformCommand("bg_octreeNodeMaxEntries 64");
        testFixture.m_console->PerformCommand("bg_octreeNodeMinEntries 32");
        testFixture.m_console->PerformCommand("bg_octreeMaxWorldExtents 16384");
        testFixture.m_octreeSystemComponent->DestroyVisibilityScene(testFixture.m_octreeScene);
        AzFramework::IVisibilityScene* visScene =
            testFixture.m_octreeSystemComponent->CreateVisibilityScene(AZ::Name("OctreeRuntimeCvarScene"));
        testFixture.m_octreeScene = azdynamic_cast<OctreeScene*>(visScene);
    }

    TEST_F(OctreeTests, InsertOrUpdateEntry_SixtyFiveOpenDrawerBounds_EntriesAreNotLost)
    {
        RecreateSceneWithRuntimeOctreeCvars(*this);

        const AZStd::pair<AZ::Vector3, AZ::Vector3> bounds[] = {
            {AZ::Vector3(-0.0102819996f, -0.00618499517f, -0.254373014f), AZ::Vector3(0.0097629996f, 0.374816999f, 0.253549993f)},
            {AZ::Vector3(0.0103460001f, 0.336131006f, 0.1699f), AZ::Vector3(0.0368430018f, 0.365886003f, 0.199202999f)},
            {AZ::Vector3(-0.0102819996f, -0.374816999f, -0.253549993f), AZ::Vector3(0.0097629996f, 0.00618499517f, 0.254373014f)},
            {AZ::Vector3(0.0103569999f, -0.366660997f, 0.170414999f), AZ::Vector3(0.0368539989f, -0.336906001f, 0.199717999f)},
            {AZ::Vector3(-0.257499993f, -0.379409999f, -0.0619120002f), AZ::Vector3(0.273200005f, 0.379409999f, 0.0619120002f)},
            {AZ::Vector3(0.273229003f, -0.0841350034f, -0.00240499992f), AZ::Vector3(0.311329007f, 0.0841350034f, 0.0214050002f)},
            {AZ::Vector3(0.273229003f, -0.0841350034f, -0.00240499992f), AZ::Vector3(0.311329007f, 0.0841350034f, 0.0214050002f)},
            {AZ::Vector3(-0.257499993f, -0.379409999f, -0.0619120002f), AZ::Vector3(0.273200005f, 0.379409999f, 0.0619120002f)},
            {AZ::Vector3(-0.305000007f, -0.381000012f, -0.381000012f), AZ::Vector3(0.324800014f, 0.381006986f, 0.40200001f)},
            {AZ::Vector3(-0.0323369987f, 0.0625389963f, 0.0279859994f), AZ::Vector3(-0.0152359996f, 0.0766139999f, 0.0460189991f)},
            {AZ::Vector3(-0.0293320008f, 0.0678950027f, 0.032869f), AZ::Vector3(-0.0201929994f, 0.0764859989f, 0.041131001f)},
            {AZ::Vector3(-0.0323369987f, -0.0766220018f, 0.0539860018f), AZ::Vector3(-0.0152359996f, -0.0556010008f, 0.0719510019f)},
            {AZ::Vector3(-0.0292680003f, -0.0765170008f, 0.0589019991f), AZ::Vector3(-0.0203460008f, -0.0667539984f, 0.066895999f)},
            {AZ::Vector3(-0.0771619976f, -0.0781669989f, 0.0364670008f), AZ::Vector3(-0.0519680008f, -0.050822001f, 0.0595510006f)},
            {AZ::Vector3(-0.0716089979f, 0.0558159985f, 0.0252199993f), AZ::Vector3(-0.0482879989f, 0.0597749986f, 0.0487800017f)},
            {AZ::Vector3(0.00199800008f, -0.0752559975f, 0.0100450004f), AZ::Vector3(0.0207780004f, -0.068715997f, 0.084691003f)},
            {AZ::Vector3(-0.154085994f, -0.0945959985f, 0.0f), AZ::Vector3(0.071543999f, 0.0945729986f, 0.140000001f)},
            {AZ::Vector3(-0.0294419993f, -0.0771109983f, 0.0289360005f), AZ::Vector3(-0.0203389991f, -0.067185998f, 0.0368629992f)},
            {AZ::Vector3(-0.0323369987f, -0.0766220018f, 0.0239860006f), AZ::Vector3(-0.0152359996f, -0.0555949993f, 0.0420139991f)},
            {AZ::Vector3(0.00197100011f, 0.0687090009f, 0.0100440001f), AZ::Vector3(0.0207780004f, 0.0752580017f, 0.0846730024f)},
            {AZ::Vector3(-0.0550150014f, -0.129391998f, -0.192000002f), AZ::Vector3(0.0550010018f, 0.0550139993f, 0.0550020002f)},
            {AZ::Vector3(-0.0550299995f, -0.194000006f, -0.0550010018f), AZ::Vector3(0.0550029986f, 0.0550240017f, 0.129391998f)},
            {AZ::Vector3(-0.055013001f, -0.0550060011f, -0.120999999f), AZ::Vector3(0.137498006f, 0.111056998f, 0.0550020002f)},
            {AZ::Vector3(0.00899800006f, -0.0184000004f, -0.0241439994f), AZ::Vector3(0.0304039996f, 0.000500999973f, -0.00212100009f)},
            {AZ::Vector3(0.0422389992f, -0.0183990002f, -0.0910449997f), AZ::Vector3(0.0700569972f, 0.000500000024f, -0.0410699993f)},
            {AZ::Vector3(0.0143520003f, 0.0534810014f, -0.0633580014f), AZ::Vector3(0.135112002f, 0.100961998f, 0.0525889993f)},
            {AZ::Vector3(-0.0402700007f, 0.0409560017f, -0.0184010006f), AZ::Vector3(-0.0124350004f, 0.0910449997f, 0.000500000024f)},
            {AZ::Vector3(-0.137509003f, -0.0549999997f, -0.0549950004f), AZ::Vector3(0.0549979992f, 0.123999998f, 0.111057997f)},
            {AZ::Vector3(-0.068148002f, -0.0525839999f, 0.0534790009f), AZ::Vector3(0.0525770001f, 0.0633499995f, 0.100962996f)},
            {AZ::Vector3(-0.0735030025f, 0.00211900007f, -0.0183979999f), AZ::Vector3(-0.0521529987f, 0.0241599996f, 0.000500000024f)},
            {AZ::Vector3(-0.0504119992f, 0.0657949969f, -0.212540001f), AZ::Vector3(0.0504009984f, 0.125796005f, 0.0521989986f)},
            {AZ::Vector3(-0.0154600004f, 0.098912999f, -0.134186998f), AZ::Vector3(-0.002996f, 0.107423f, -0.0918970034f)},
            {AZ::Vector3(-0.0550069995f, -0.0549950004f, -0.259000003f), AZ::Vector3(0.0549889989f, 0.129934996f, 0.0478960015f)},
            {AZ::Vector3(-0.0479039997f, -0.0511999987f, -0.0410000011f), AZ::Vector3(0.128995001f, 0.0479199998f, 0.0410000011f)},
            {AZ::Vector3(-0.0110360002f, -0.0128690004f, 0.0514709987f), AZ::Vector3(0.0114580002f, 0.0119270002f, 0.0540000014f)},
            {AZ::Vector3(0.053537f, 0.0608329996f, -0.0345750004f), AZ::Vector3(0.123857997f, 0.0791620016f, 0.0346359983f)},
            {AZ::Vector3(0.0871429965f, 0.0770569965f, -0.0128070004f), AZ::Vector3(0.0891690031f, 0.0782350004f, -0.00848400034f)},
            {AZ::Vector3(0.096469f, 0.0754650012f, -0.00100100006f), AZ::Vector3(0.100804001f, 0.0762749985f, 0.00100000005f)},
            {AZ::Vector3(0.0871379972f, 0.0770580024f, 0.00847200025f), AZ::Vector3(0.0891600028f, 0.0782229975f, 0.0128009999f)},
            {AZ::Vector3(0.0755840018f, 0.0786309987f, -0.00100100006f), AZ::Vector3(0.0797209963f, 0.0802820027f, 0.00100100006f)},
            {AZ::Vector3(0.0619670004f, 0.0815429986f, -0.00135000004f), AZ::Vector3(0.0647780001f, 0.081644997f, 0.00135000004f)},
            {AZ::Vector3(0.112921998f, 0.0699419975f, -0.00164699997f), AZ::Vector3(0.115915f, 0.0719019994f, 0.00164799998f)},
            {AZ::Vector3(-0.0162749998f, -0.0163150001f, 0.0505589992f), AZ::Vector3(0.0163170006f, 0.0163049996f, 0.0539150015f)},
            {AZ::Vector3(0.0582400002f, 0.0651559979f, -0.0300650001f), AZ::Vector3(0.121088997f, 0.0816629976f, 0.0300130006f)},
            {AZ::Vector3(0.0831279978f, 0.0759980008f, -0.00499999989f), AZ::Vector3(0.0929759964f, 0.0777370036f, 0.00499999989f)},
            {AZ::Vector3(0.0870530009f, 0.0771889985f, -0.0265500005f), AZ::Vector3(0.089745f, 0.0778250024f, -0.0231560003f)},
            {AZ::Vector3(0.0865570009f, 0.0769210011f, 0.0234089997f), AZ::Vector3(0.0897559971f, 0.0779479966f, 0.0265909992f)},
            {AZ::Vector3(-0.0463970006f, -0.0432970002f, 0.0284509994f), AZ::Vector3(0.064147003f, 0.0432449989f, 0.0562539995f)},
            {AZ::Vector3(0.0540339984f, 0.0620509982f, -0.034012001f), AZ::Vector3(0.123515002f, 0.080982998f, 0.033987999f)},
            {AZ::Vector3(-0.0478370003f, -0.0511999987f, -0.0439900011f), AZ::Vector3(0.132020995f, 0.0796990022f, 0.0545759983f)},
            {AZ::Vector3(-0.0137160001f, -0.0137160001f, 0.0604390018f), AZ::Vector3(0.0813070014f, 0.0812740028f, 0.0968020037f)},
            {AZ::Vector3(0.0534529984f, 0.00647100015f, 0.0693849996f), AZ::Vector3(0.075011f, 0.031702999f, 0.0943790004f)},
            {AZ::Vector3(-0.039489001f, -0.0394919999f, 0.0800359994f), AZ::Vector3(-0.0237130001f, -0.0237150006f, 0.0915950015f)},
            {AZ::Vector3(-0.0400779992f, -0.0400739983f, 0.0815680027f), AZ::Vector3(-0.0338109992f, -0.0338039994f, 0.0900660008f)},
            {AZ::Vector3(-0.0406729989f, -0.0406729989f, 0.0817650035f), AZ::Vector3(-0.0345840007f, -0.0345939994f, 0.0898749977f)},
            {AZ::Vector3(0.00646900013f, 0.0534670018f, 0.0693269968f), AZ::Vector3(0.0317599997f, 0.0750309974f, 0.0943899974f)},
            {AZ::Vector3(0.0294189993f, 0.0293959994f, 0.0649880022f), AZ::Vector3(0.0514109991f, 0.0514100008f, 0.0717969984f)},
            {AZ::Vector3(-0.0440259986f, -0.0440229997f, 0.0520000011f), AZ::Vector3(0.0440169983f, 0.0440169983f, 0.106799997f)},
            {AZ::Vector3(-0.0152559998f, -0.0719730034f, 0.0110609997f), AZ::Vector3(0.0152559998f, 0.0719619989f, 0.0264410004f)},
            {AZ::Vector3(-0.00201099995f, -0.103946f, -0.0222490001f), AZ::Vector3(0.00204099994f, -0.0810000002f, 0.0186950006f)},
            {AZ::Vector3(-0.00573999994f, -0.0887859985f, -0.0259460006f), AZ::Vector3(0.00574700022f, -0.0454900004f, -0.014405f)},
            {AZ::Vector3(-0.028616f, -0.102962002f, -0.01449f), AZ::Vector3(0.028616f, 0.100570001f, 0.0659999996f)},
            {AZ::Vector3(-0.0315200016f, -0.0548489988f, -0.00250099995f), AZ::Vector3(0.0315250009f, 0.0548500009f, 0.0101150004f)},
            {AZ::Vector3(-0.0105010001f, 0.00248200004f, 0.000132999994f), AZ::Vector3(0.0105020003f, 0.0263449997f, 0.0538580008f)},
            {AZ::Vector3(-0.00893099979f, -8.39999993e-05f, 0.0360900015f), AZ::Vector3(0.00893099979f, 0.0109069999f, 0.0538999997f)},
        };

        AZStd::vector<AzFramework::VisibilityEntry> visEntries(AZ_ARRAY_SIZE(bounds));
        for (size_t i = 0; i < visEntries.size(); ++i)
        {
            visEntries[i].m_boundingVolume = AZ::Aabb::CreateFromMinMax(bounds[i].first, bounds[i].second);
            m_octreeScene->InsertOrUpdateEntry(visEntries[i]);
        }

        ValidateEntryCountEqualsExpectedCount(m_octreeScene, static_cast<uint32_t>(visEntries.size()));
        EXPECT_LT(m_octreeScene->GetNodeCount(), 4096u);
    }

    TEST_F(OctreeTests, InsertOrUpdateEntry_SixtyFiveIdenticalPointBounds_DoesNotHang)
    {
        RecreateSceneWithRuntimeOctreeCvars(*this);

        AzFramework::VisibilityEntry visEntry;
        visEntry.m_boundingVolume = AZ::Aabb::CreateFromMinMax(AZ::Vector3::CreateZero(), AZ::Vector3::CreateZero());
        AZStd::vector<AzFramework::VisibilityEntry> visEntries(65, visEntry);

        for (AzFramework::VisibilityEntry& entry : visEntries)
        {
            m_octreeScene->InsertOrUpdateEntry(entry);
        }

        ValidateEntryCountEqualsExpectedCount(m_octreeScene, static_cast<uint32_t>(visEntries.size()));
        EXPECT_LT(m_octreeScene->GetNodeCount(), 4096u);
    }

    TEST_F(OctreeTests, InsertOrUpdateEntry_SixtyFiveNullBounds_DoesNotHang)
    {
        RecreateSceneWithRuntimeOctreeCvars(*this);

        AzFramework::VisibilityEntry visEntry;
        visEntry.m_boundingVolume = AZ::Aabb::CreateNull();
        AZStd::vector<AzFramework::VisibilityEntry> visEntries(65, visEntry);

        for (AzFramework::VisibilityEntry& entry : visEntries)
        {
            m_octreeScene->InsertOrUpdateEntry(entry);
        }

        ValidateEntryCountEqualsExpectedCount(m_octreeScene, static_cast<uint32_t>(visEntries.size()));
        EXPECT_LT(m_octreeScene->GetNodeCount(), 4096u);
    }
}
