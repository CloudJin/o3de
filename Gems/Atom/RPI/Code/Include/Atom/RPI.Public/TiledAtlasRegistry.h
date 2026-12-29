/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */
#pragma once

#include <Atom/RHI/DrawList.h>
#include <Atom/RPI.Public/Configuration.h>
#include <Atom/RPI.Public/Base.h>
#include <Atom/RPI.Public/View.h>
#include <AzCore/Name/Name.h>
#include <AzCore/std/containers/vector.h>
#include <AzCore/std/parallel/mutex.h>

namespace AZ
{
    namespace RPI
    {
        class RenderPipeline;

        //! Product registry for Isaac Lab tiled offscreen atlases.
        //! Native Host registers one entry per atlas pipeline; RasterPass /
        //! FullscreenTrianglePass / Scene cull use it for same-pass multi-tile draws.
        //! Not claimed equivalent to Isaac RTX tiled rendering.
        struct ATOM_RPI_PUBLIC_API TiledAtlasEntry
        {
            Name m_pipelineName;
            const RenderPipeline* m_pipeline = nullptr;
            uint32_t m_tileCount = 0;
            uint32_t m_cols = 0;
            uint32_t m_rows = 0;
            uint32_t m_tileWidth = 0;
            uint32_t m_tileHeight = 0;
            AZStd::vector<ViewPtr> m_tileViews;
        };

        class ATOM_RPI_PUBLIC_API TiledAtlasRegistry
        {
        public:
            static TiledAtlasRegistry& Instance();

            void Register(TiledAtlasEntry entry);
            void UnregisterByPipelineName(const Name& pipelineName);
            void UnregisterByPipeline(const RenderPipeline* pipeline);

            //! Copy-out lookup so callers do not hold a pointer into the registry vector.
            bool TryGetByPipeline(const RenderPipeline* pipeline, TiledAtlasEntry& outEntry) const;
            bool TryGetByPipelineName(const Name& pipelineName, TiledAtlasEntry& outEntry) const;

            //! Append tile Views that are not already present so Scene culls each env camera.
            void AppendMissingTileViews(
                const RenderPipeline* pipeline,
                RHI::DrawListMask drawListMask,
                AZStd::vector<ViewPtr>& inoutViews,
                RHI::DrawListMask& inoutGlobalMask) const;

        private:
            TiledAtlasRegistry() = default;

            mutable AZStd::mutex m_mutex;
            AZStd::vector<TiledAtlasEntry> m_entries;
        };
    } // namespace RPI
} // namespace AZ
