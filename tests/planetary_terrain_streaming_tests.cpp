#include <vice/runtime/planetary_terrain_streaming.hpp>

#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <iostream>
#include <thread>

namespace {

vice::world::PlanetaryTerrainTileId tile(
    const vice::world::PersistentId body,
    const std::uint8_t level,
    const std::uint32_t x,
    const std::uint32_t y
) {
    return {.body=body,.face=vice::world::PlanetaryCubeFace::positive_x,
            .level=level,.x=x,.y=y};
}

vice::world::PersistentId body_id() {
    vice::world::PersistentId::Bytes bytes{};
    bytes[15]=91U;
    return vice::world::PersistentId{bytes};
}

vice::world::PlanetaryTerrainBuildResult make_build(
    const vice::world::PlanetaryTerrainTileId& id,
    const bool fail=false
) {
    vice::world::PlanetaryTerrainBuildResult result;
    if (fail) {
        result.diagnostics="test builder failure";
        return result;
    }
    result.mesh.tile=id;
    result.mesh.vertices.resize(3U);
    result.mesh.indices={0U,1U,2U};
    result.mesh.surface_vertex_count=3U;
    result.mesh.surface_index_count=3U;
    result.mesh.cpu_bytes=256U;
    return result;
}

} // namespace

int main() {
    using namespace vice;
    jobs::Scheduler scheduler{jobs::SchedulerConfig{.worker_count=2U}};
    const auto id=body_id();
    const auto parent=tile(id,0U,0U,0U);
    const auto child_a=tile(id,1U,0U,0U);
    const auto child_b=tile(id,1U,1U,0U);

    runtime::PlanetaryTerrainStreamer streamer{
        scheduler,
        [](const world::PlanetaryTerrainTileId& requested) {
            if (requested.level>0U) {
                std::this_thread::sleep_for(std::chrono::milliseconds{60});
            }
            return make_build(requested);
        },
        runtime::PlanetaryTerrainStreamBudgets{
            .maximum_pending_tasks=4U,
            .maximum_publish_per_pump=4U,
            .maximum_tracked_tiles=32U,
            .maximum_resident_bytes=2'048U,
            .maximum_tile_bytes=512U,
            .maximum_completed_pending_bytes=2'048U,
        }
    };
    assert(streamer.valid());

    const std::array selected{child_a};
    const auto request=streamer.request(selected,1U);
    assert(request);
    assert(request.scheduled_tiles==2U);

    bool parent_resident=false;
    for (unsigned i=0U;i<100U&&!parent_resident;++i) {
        const auto pumped=streamer.pump(2U+i);
        assert(pumped);
        parent_resident=static_cast<bool>(streamer.resident_mesh(parent));
        if (!parent_resident) std::this_thread::sleep_for(std::chrono::milliseconds{2});
    }
    assert(parent_resident);
    const auto fallback=streamer.draw_tiles(selected);
    assert(fallback.size()==1U&&fallback.front()==parent);

    bool child_resident=false;
    for (unsigned i=0U;i<100U&&!child_resident;++i) {
        const auto pumped=streamer.pump(200U+i);
        assert(pumped);
        child_resident=static_cast<bool>(streamer.resident_mesh(child_a));
        if (!child_resident) std::this_thread::sleep_for(std::chrono::milliseconds{2});
    }
    assert(child_resident);
    const auto child_draw=streamer.draw_tiles(selected);
    assert(child_draw.size()==1U&&child_draw.front()==child_a);

    const std::array two_children{child_a,child_b};
    const auto second_request=streamer.request(two_children,400U);
    assert(second_request);
    assert(second_request.scheduled_tiles==1U);
    const auto sibling_fallback=streamer.draw_tiles(two_children);
    assert(sibling_fallback.size()==1U&&sibling_fallback.front()==parent);

    bool second_resident=false;
    for (unsigned i=0U;i<100U&&!second_resident;++i) {
        const auto pumped=streamer.pump(500U+i);
        assert(pumped);
        second_resident=static_cast<bool>(streamer.resident_mesh(child_b));
        if (!second_resident) std::this_thread::sleep_for(std::chrono::milliseconds{2});
    }
    assert(second_resident);
    const auto both_draw=streamer.draw_tiles(two_children);
    assert(both_draw.size()==2U);
    assert(std::find(both_draw.begin(),both_draw.end(),child_a)!=both_draw.end());
    assert(std::find(both_draw.begin(),both_draw.end(),child_b)!=both_draw.end());

    const auto stats=streamer.stats();
    assert(stats.resident_tiles>=2U);
    assert(stats.resident_bytes<=2'048U);
    assert(stats.tracked_tiles<=32U);

    jobs::Scheduler limited_scheduler{jobs::SchedulerConfig{.worker_count=1U}};
    runtime::PlanetaryTerrainStreamer limited{
        limited_scheduler,
        [](const world::PlanetaryTerrainTileId& requested) { return make_build(requested); },
        runtime::PlanetaryTerrainStreamBudgets{
            .maximum_pending_tasks=1U,.maximum_publish_per_pump=1U,
            .maximum_tracked_tiles=8U,.maximum_resident_bytes=512U,
            .maximum_tile_bytes=256U,.maximum_completed_pending_bytes=512U,
        }
    };
    const auto limited_request=limited.request(selected,1U);
    assert(limited_request);
    assert(limited_request.scheduled_tiles==1U);
    assert(limited_request.deferred_tiles==1U);
    for (unsigned i=0U;i<100U&&limited.stats().resident_tiles==0U;++i) {
        static_cast<void>(limited.pump(2U+i));
        std::this_thread::sleep_for(std::chrono::milliseconds{2});
    }
    const auto follow_up=limited.request(selected,200U);
    assert(follow_up);
    assert(follow_up.scheduled_tiles==1U);

    runtime::PlanetaryTerrainStreamer failing{
        scheduler,
        [](const world::PlanetaryTerrainTileId& requested) {
            return make_build(requested,true);
        },
        runtime::PlanetaryTerrainStreamBudgets{
            .maximum_pending_tasks=2U,.maximum_publish_per_pump=1U,
            .maximum_tracked_tiles=8U,.maximum_resident_bytes=512U,
            .maximum_tile_bytes=256U,.maximum_completed_pending_bytes=512U,
        }
    };
    const std::array only_parent{parent};
    assert(failing.request(only_parent,1U));
    bool failed=false;
    for (unsigned i=0U;i<100U&&!failed;++i) {
        const auto pumped=failing.pump(2U+i);
        failed=pumped.failed_tiles>0U;
        if (!failed) std::this_thread::sleep_for(std::chrono::milliseconds{2});
    }
    assert(failed);
    assert(failing.retry_failed(parent,300U));

    // Failed tiles from old selections must not permanently occupy the
    // tracked-tile cap after the camera moves to another cube face.
    runtime::PlanetaryTerrainStreamer stale_failed{
        scheduler,
        [](const world::PlanetaryTerrainTileId& requested) {
            return make_build(requested,true);
        },
        runtime::PlanetaryTerrainStreamBudgets{
            .maximum_pending_tasks=1U,.maximum_publish_per_pump=1U,
            .maximum_tracked_tiles=1U,.maximum_resident_bytes=512U,
            .maximum_tile_bytes=256U,.maximum_completed_pending_bytes=512U,
        }
    };
    assert(stale_failed.request(only_parent,1U));
    bool stale_failed_ready=false;
    for (unsigned i=0U;i<100U&&!stale_failed_ready;++i) {
        const auto pumped=stale_failed.pump(2U+i);
        stale_failed_ready=pumped.failed_tiles>0U;
        if (!stale_failed_ready) std::this_thread::sleep_for(std::chrono::milliseconds{2});
    }
    assert(stale_failed_ready);
    auto other_face_tile=parent;
    other_face_tile.face=world::PlanetaryCubeFace::negative_x;
    const std::array moved_selection{other_face_tile};
    const auto moved_request=stale_failed.request(moved_selection,200U);
    assert(moved_request);
    assert(moved_request.scheduled_tiles==1U);
    assert(moved_request.deferred_tiles==0U);
    assert(stale_failed.stats().failed_tiles==0U);
    assert(stale_failed.stats().tracked_tiles==1U);

    std::cout<<"planetary tile streaming, parent fallback and bounded worker admission passed\n";
    return 0;
}
