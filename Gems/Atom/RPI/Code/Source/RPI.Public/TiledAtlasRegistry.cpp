/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#include <Atom/RPI.Public/TiledAtlasRegistry.h>
#include <Atom/RPI.Public/RenderPipeline.h>
#include <Atom/RPI.Public/View.h>

namespace AZ
{
    namespace RPI
    {
        TiledAtlasRegistry& TiledAtlasRegistry::Instance()
        {
            static TiledAtlasRegistry s_instance;
            return s_instance;
        }

        void TiledAtlasRegistry::Register(TiledAtlasEntry entry)
        {
            AZStd::scoped_lock lock(m_mutex);
            for (auto it = m_entries.begin(); it != m_entries.end();)
            {
                const bool sameName = (!entry.m_pipelineName.IsEmpty() && it->m_pipelineName == entry.m_pipelineName);
                const bool samePtr = (entry.m_pipeline != nullptr && it->m_pipeline == entry.m_pipeline);
                if (sameName || samePtr)
                {
                    it = m_entries.erase(it);
                }
                else
                {
                    ++it;
                }
            }
            m_entries.push_back(AZStd::move(entry));
        }

        void TiledAtlasRegistry::UnregisterByPipelineName(const Name& pipelineName)
        {
            if (pipelineName.IsEmpty())
            {
                return;
            }
            AZStd::scoped_lock lock(m_mutex);
            for (auto it = m_entries.begin(); it != m_entries.end();)
            {
                if (it->m_pipelineName == pipelineName)
                {
                    it = m_entries.erase(it);
                }
                else
                {
                    ++it;
                }
            }
        }

        void TiledAtlasRegistry::UnregisterByPipeline(const RenderPipeline* pipeline)
        {
            if (pipeline == nullptr)
            {
                return;
            }
            const Name pipelineId = pipeline->GetId();
            AZStd::scoped_lock lock(m_mutex);
            for (auto it = m_entries.begin(); it != m_entries.end();)
            {
                if (it->m_pipeline == pipeline ||
                    (!it->m_pipelineName.IsEmpty() && it->m_pipelineName == pipelineId))
                {
                    it = m_entries.erase(it);
                }
                else
                {
                    ++it;
                }
            }
        }

        bool TiledAtlasRegistry::TryGetByPipeline(const RenderPipeline* pipeline, TiledAtlasEntry& outEntry) const
        {
            outEntry = {};
            if (pipeline == nullptr)
            {
                return false;
            }
            const Name pipelineId = pipeline->GetId();
            AZStd::scoped_lock lock(m_mutex);
            for (const TiledAtlasEntry& entry : m_entries)
            {
                if (entry.m_pipeline == pipeline ||
                    (!entry.m_pipelineName.IsEmpty() && entry.m_pipelineName == pipelineId))
                {
                    outEntry = entry;
                    return true;
                }
            }
            return false;
        }

        bool TiledAtlasRegistry::TryGetByPipelineName(const Name& pipelineName, TiledAtlasEntry& outEntry) const
        {
            outEntry = {};
            if (pipelineName.IsEmpty())
            {
                return false;
            }
            AZStd::scoped_lock lock(m_mutex);
            for (const TiledAtlasEntry& entry : m_entries)
            {
                if (entry.m_pipelineName == pipelineName)
                {
                    outEntry = entry;
                    return true;
                }
            }
            return false;
        }

        void TiledAtlasRegistry::AppendMissingTileViews(
            const RenderPipeline* pipeline,
            RHI::DrawListMask drawListMask,
            AZStd::vector<ViewPtr>& inoutViews,
            RHI::DrawListMask& inoutGlobalMask) const
        {
            TiledAtlasEntry entry;
            if (!TryGetByPipeline(pipeline, entry) || entry.m_tileViews.empty())
            {
                return;
            }

            for (const ViewPtr& tileView : entry.m_tileViews)
            {
                if (!tileView)
                {
                    continue;
                }
                bool alreadyPresent = false;
                for (const ViewPtr& existing : inoutViews)
                {
                    if (existing == tileView)
                    {
                        alreadyPresent = true;
                        break;
                    }
                }
                if (alreadyPresent)
                {
                    continue;
                }
                tileView->SetDrawListMask(drawListMask);
                inoutViews.push_back(tileView);
                inoutGlobalMask |= drawListMask;
            }
        }
    } // namespace RPI
} // namespace AZ
