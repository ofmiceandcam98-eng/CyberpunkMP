#pragma once

/**
 * One file per record, with optimistic concurrency - the mechanism, knowing nothing about
 * what a record IS.
 *
 * WHAT THIS REPLACES, AND WHY ATOMICITY WAS NOT ENOUGH
 *
 * PlayerStore::Flush serialised EVERY record and atomically replaced players.json. Each
 * write was individually crash-safe - AtomicWrite gets the temp-write, fsync and rename
 * order right, and that part was never the problem. The problem is that a whole-document
 * write carries the writer's ENTIRE view of the world, including the records it has not
 * touched since it loaded them.
 *
 * So with two server instances: A loads, B loads. A changes player 1 and flushes - the file
 * now holds A's view, in which player 2 is whatever it was at A's load. B changes player 2
 * and flushes - the file now holds B's view, in which player 1 is whatever it was at B's
 * load. A's work is gone. Nothing crashed, both writes were atomic, both succeeded, and the
 * file is valid JSON the whole way through. That is the worst shape a data-loss bug can
 * take, and a mutex cannot fix it because the writers are different PROCESSES.
 *
 * Two changes together fix it:
 *
 *   1. A record is written to its OWN file. Two instances touching different players no
 *      longer write the same bytes, so the common case stops being a conflict at all.
 *
 *   2. A write is refused if the file changed since we last read it. That is the case
 *      per-record files do NOT solve: the same player on two instances. There is no generic
 *      way to merge two divergent records, so this layer REFUSES rather than guessing, and
 *      says so loudly. A refusal keeps both versions - the other instance's on disk, ours
 *      still in memory and still dirty - where a silent overwrite keeps one.
 *
 * WHY EXACT CONTENT RATHER THAN A HASH
 *
 * The last-known bytes of each record are kept, not a digest of them. A digest would make
 * both questions this layer answers - "has it changed?" and "has somebody else changed it?"
 * - probabilistic, and the failure mode of a collision is a SKIPPED WRITE, which is the
 * precise bug being fixed. The cost is one copy of each record's JSON held in memory, which
 * is the same order as the parsed structs the caller already holds, and it buys exactness
 * rather than an argument about collision probability.
 *
 * WHAT THIS LAYER DOES NOT DO
 *
 * It never deletes a file. PlayerStore only ever appends records and mutates them in place -
 * the one clear() is on a parse failure, where deleting player files would be the worst
 * possible response. So there is no reconciliation pass and no tombstones, and adding
 * either later must be a deliberate decision rather than a convenience.
 *
 * It does not lease, own or arbitrate. It DETECTS a concurrent writer; deciding which
 * instance is allowed to own a player is a layer above this one and does not exist yet.
 */

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include <spdlog/spdlog.h>

#include "AtomicWrite.h"

namespace RecordFiles
{

// ---------------------------------------------------------------------------------------
// Outcomes
// ---------------------------------------------------------------------------------------

enum class Result
{
    Written = 0,
    Unchanged,
    Conflict,
    Failed,
};

inline const char* Describe(Result aResult)
{
    switch (aResult)
    {
    case Result::Written:   return "written";
    case Result::Unchanged: return "unchanged, so not rewritten";
    case Result::Conflict:  return "REFUSED - another writer changed this record since we read it";
    case Result::Failed:    return "the write failed; the previous file is intact";
    }

    return "unknown";
}

// ---------------------------------------------------------------------------------------
// Naming
// ---------------------------------------------------------------------------------------

/**
 * A filename that cannot escape the directory, and that two different ids can never share.
 *
 * Discord ids are numeric in practice, but this store accepts arbitrary strings and the id
 * is about to become a PATH. An id containing a separator or "    " would otherwise write
 * outside the directory, and any lossy sanitisation - replacing the awkward characters -
 * would let two different ids collapse onto one filename, which is silent data loss dressed
 * as tidiness.
 *
 * So: ids that are already safe are used verbatim, which keeps the directory readable by
 * eye for every real player. Anything else is hex-encoded with an "x." prefix, which is
 * reversible, collision-free, and obvious when seen. The prefix cannot be produced by the
 * verbatim branch, because "." is not in the allowlist.
 */
inline std::string SafeName(const std::string& acId)
{
    const auto plain = [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
               c == '_' || c == '-';
    };

    bool safe = !acId.empty() && acId.size() <= 64;

    for (const char c : acId)
    {
        if (!plain(c))
        {
            safe = false;
            break;
        }
    }

    if (safe)
        return acId;

    static const char* kHex = "0123456789abcdef";
    std::string out = "x.";
    out.reserve(2 + acId.size() * 2);

    for (const unsigned char c : acId)
    {
        out.push_back(kHex[c >> 4]);
        out.push_back(kHex[c & 0x0F]);
    }

    return out;
}

// ---------------------------------------------------------------------------------------
// The shard
// ---------------------------------------------------------------------------------------

/**
 * One directory of record files, plus what we believe is in each of them.
 *
 * Seen holds the EXACT bytes last read from or written to each file. It is the whole basis
 * of both decisions this layer makes, so a record missing from Seen means "we have never
 * seen this file", which is treated as a potential conflict rather than as empty - see
 * Write.
 */
struct Shard
{
    std::filesystem::path Dir;
    std::map<std::string, std::string> Seen;   // safe filename -> exact bytes
};

inline std::filesystem::path PathFor(const Shard& acShard, const std::string& acId)
{
    return acShard.Dir / (SafeName(acId) + ".json");
}

inline bool ReadWhole(const std::filesystem::path& acPath, std::string& aOut)
{
    std::ifstream file(acPath, std::ios::binary);

    if (!file.is_open())
        return false;

    std::ostringstream buffer;
    buffer << file.rdbuf();
    aOut = buffer.str();

    return true;
}

/**
 * Read every record file in the directory, remembering the exact bytes of each.
 *
 * Returns the contents in filename order, which is stable and lets a caller log something
 * reproducible. A file that cannot be read is REPORTED AND SKIPPED rather than aborting the
 * load: one unreadable player must not stop a server from starting, and the alternative -
 * treating the directory as empty - would let the next flush write fresh files over
 * everybody.
 */
inline std::vector<std::string> LoadAll(Shard& aShard, size_t* apSkipped = nullptr)
{
    std::vector<std::string> out;
    size_t skipped = 0;

    if (apSkipped != nullptr)
        *apSkipped = 0;

    std::error_code ec;

    if (!std::filesystem::is_directory(aShard.Dir, ec))
        return out;

    std::vector<std::filesystem::path> files;

    for (const auto& entry : std::filesystem::directory_iterator(aShard.Dir, ec))
    {
        if (entry.is_regular_file(ec) && entry.path().extension() == ".json")
            files.push_back(entry.path());
    }

    std::sort(files.begin(), files.end());

    for (const auto& path : files)
    {
        std::string bytes;

        if (!ReadWhole(path, bytes))
        {
            spdlog::error("Could not read record file {} - SKIPPED. It is left untouched; the "
                          "record it holds will be missing from this instance until it can be "
                          "read.",
                          path.string());
            ++skipped;
            continue;
        }

        aShard.Seen[path.stem().string()] = bytes;
        out.push_back(bytes);
    }

    if (apSkipped != nullptr)
        *apSkipped = skipped;

    return out;
}

/**
 * Write one record, unless it is unchanged or somebody else got there first.
 *
 * THE ORDER OF THE TWO CHECKS IS THE DESIGN.
 *
 * Unchanged is tested first, against what we last saw. That makes a flush of a thousand
 * records where one moved write exactly one file, which is the point of the whole exercise -
 * and it means an instance that holds a player read-only never writes their file at all, so
 * it can never conflict with the instance that is actually changing them.
 *
 * Only then is the disk consulted. If the file no longer matches what we last saw, another
 * writer has changed it, and there is no generic way to reconcile two divergent records. So
 * it REFUSES. The caller keeps its copy, keeps it dirty, and the other instance's version
 * stays on disk - two versions preserved, rather than one chosen by whoever flushed last.
 *
 * A file that is missing while Seen has no entry for it is NOT a conflict - that is a record
 * this instance created, written for the first time. A file that is missing while Seen DOES
 * have an entry is a conflict: somebody deleted it, and recreating it would undo whatever
 * that deletion meant.
 */
inline Result Write(Shard& aShard, const std::string& acId, const std::string& acPayload,
                    std::string* apDetail = nullptr)
{
    const auto detail = [apDetail](const std::string& acWhy) {
        if (apDetail != nullptr)
            *apDetail = acWhy;
    };

    const auto name = SafeName(acId);
    const auto path = aShard.Dir / (name + ".json");
    const auto seen = aShard.Seen.find(name);
    const bool everSeen = seen != aShard.Seen.end();

    if (everSeen && seen->second == acPayload)
    {
        detail("identical to what is already there");
        return Result::Unchanged;
    }

    std::string onDisk;
    const bool present = ReadWhole(path, onDisk);

    if (present && !everSeen)
    {
        detail("a file for this record exists that this instance never read");
        return Result::Conflict;
    }

    if (present && onDisk != seen->second)
    {
        detail("the file changed since this instance read it");
        return Result::Conflict;
    }

    if (!present && everSeen)
    {
        detail("the file we read has been deleted");
        return Result::Conflict;
    }

    std::error_code ec;
    std::filesystem::create_directories(aShard.Dir, ec);

    std::string reason;

    if (!AtomicWrite::Replace(path, acPayload, &reason))
    {
        detail(reason);
        return Result::Failed;
    }

    // Believed only once it is on the disk, in that order - the same rule the migration
    // path follows. Updating Seen first would make a failed write look like a success to
    // every later comparison.
    aShard.Seen[name] = acPayload;

    detail(reason);   // may carry a non-fatal note, such as a backup that could not be taken
    return Result::Written;
}

} // namespace RecordFiles
