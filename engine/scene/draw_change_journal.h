#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <limits>
#include <vector>

namespace cse::warp::scene {

// Owner-thread journal. A consumer may skip frames, so it asks for all
// changes newer than its last acknowledged revision. When history expires,
// scanning the authoritative draw revisions preserves correctness.
class DrawChangeJournal {
public:
    struct QueryStats {
        std::size_t visited = 0;
        bool fullScan = false;
    };

    explicit DrawChangeJournal(std::size_t maxEvents = 262144,
                               std::size_t maxBatches = 256)
        : maxEvents_(maxEvents), maxBatches_(maxBatches) {}

    void reset(std::size_t itemCount, std::uint64_t revision) {
        batches_.clear();
        eventCount_ = 0;
        floor_ = revision;
        lastRecorded_.assign(itemCount, 0);
        visited_.assign(itemCount, 0);
        queryEpoch_ = 0;
    }

    void record(std::size_t index, std::uint64_t revision) {
        // An oversized revision cannot be represented within the budget.
        // Expire the entire revision and let older consumers use a full scan.
        if (index >= lastRecorded_.size() || revision <= floor_) return;
        if (lastRecorded_[index] == revision) return;
        lastRecorded_[index] = revision;
        if (maxEvents_ == 0 || maxBatches_ == 0) {
            expireThrough(revision);
            return;
        }
        if (batches_.empty() || batches_.back().revision != revision)
            batches_.push_back({revision, {}});
        batches_.back().indices.push_back(index);
        ++eventCount_;
        while (batches_.size() > maxBatches_ || eventCount_ > maxEvents_) {
            const auto expired = batches_.front().revision;
            eventCount_ -= batches_.front().indices.size();
            batches_.pop_front();
            floor_ = std::max(floor_, expired);
        }
    }

    template<class ItemRevision>
    std::vector<std::size_t> since(std::uint64_t revision, std::uint64_t current,
                                   ItemRevision itemRevision, QueryStats* stats = nullptr) const {
        if (stats) *stats = {};
        std::vector<std::size_t> result;
        if (revision >= current) return result;
        if (revision < floor_) {
            if (stats) stats->fullScan = true;
            for (std::size_t i = 0; i < lastRecorded_.size(); ++i) {
                if (stats) ++stats->visited;
                if (itemRevision(i) > revision) result.push_back(i);
            }
            return result;
        }
        if (++queryEpoch_ == 0) {
            std::fill(visited_.begin(), visited_.end(), 0);
            queryEpoch_ = 1;
        }
        for (auto batch = batches_.rbegin(); batch != batches_.rend(); ++batch) {
            if (batch->revision <= revision) break;
            for (const auto i : batch->indices) {
                if (stats) ++stats->visited;
                if (visited_[i] == queryEpoch_) continue;
                visited_[i] = queryEpoch_;
                result.push_back(i);
            }
        }
        return result;
    }

private:
    struct Batch {
        std::uint64_t revision;
        std::vector<std::size_t> indices;
    };
    void expireThrough(std::uint64_t revision) {
        batches_.clear();
        eventCount_ = 0;
        floor_ = std::max(floor_, revision);
    }
    const std::size_t maxEvents_, maxBatches_;
    std::size_t eventCount_ = 0;
    std::uint64_t floor_ = 0;
    std::deque<Batch> batches_;
    std::vector<std::uint64_t> lastRecorded_;
    mutable std::vector<std::uint32_t> visited_;
    mutable std::uint32_t queryEpoch_ = 0;
};

} // namespace cse::warp::scene
