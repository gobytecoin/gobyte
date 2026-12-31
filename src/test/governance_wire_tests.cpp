// Copyright (c) 2026 The Dash Core developers
// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <governance/governance.h>
#include <governance/governance-object.h>
#include <governance/governance-vote.h>
#include <serialize.h>
#include <spork.h>
#include <streams.h>
#include <uint256.h>
#include <utilstrencodings.h>
#include <utiltime.h>
#include <validation.h>
#include <version.h>

#include <test/test_gobyte.h>

#include <boost/test/unit_test.hpp>

#include <ios>
#include <stdexcept>
#include <string>
#include <vector>

// Internal to governance-classes.cpp
extern std::vector<std::string> SplitBy(const std::string& strCommand, const std::string& strDelimit);

BOOST_FIXTURE_TEST_SUITE(governance_wire_tests, BasicTestingSetup)

namespace {
void WriteVoteHeader(CDataStream& ss)
{
    ss << COutPoint(uint256S("1"), 0) << uint256S("1") << int{1} << int{1} << int64_t{1700000000};
}

CDataStream MakeVote(int type, size_t sig_size)
{
    CDataStream ss(type, PROTOCOL_VERSION);
    WriteVoteHeader(ss);
    ss << std::vector<unsigned char>(sig_size, 0xaa);
    return ss;
}

void WriteSporkHeader(CDataStream& ss)
{
    ss << int{SPORK_2_INSTANTSEND_ENABLED} << int64_t{0} << int64_t{1700000000};
}

// A trigger as it arrives from a peer: the data isn't parsed yet
CGovernanceObject MakeObject(const std::string& data)
{
    CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
    ss << uint256() << int{1} << int64_t{1700000000} << uint256S("2") << std::vector<unsigned char>(data.begin(), data.end())
       << int{GOVERNANCE_OBJECT_TRIGGER} << COutPoint() << std::vector<unsigned char>(96, 0xaa);
    CGovernanceObject object;
    ss >> object;
    return object;
}

// Valid JSON with this many levels, at least 2
std::string MakeNested(size_t depth)
{
    return "{\"type\":2,\"x\":" + std::string(depth - 1, '[') + std::string(depth - 1, ']') + "}";
}

bool IsTooLarge(const std::ios_base::failure& e)
{
    return std::string(e.what()).find("size too large") != std::string::npos;
}
} // namespace

BOOST_AUTO_TEST_CASE(vote_signature_size)
{
    for (size_t size : {0, 64, 66, 95, 97, 128}) {
        CDataStream ss = MakeVote(SER_NETWORK, size);
        CGovernanceVote vote;
        BOOST_CHECK_THROW(ss >> vote, std::ios_base::failure);
    }
    for (size_t size : {65, 96}) {
        CDataStream ss = MakeVote(SER_NETWORK, size);
        const std::string bytes = ss.str();
        CGovernanceVote vote;
        BOOST_REQUIRE_NO_THROW(ss >> vote);
        BOOST_CHECK(ss.empty());
        CDataStream out(SER_NETWORK, PROTOCOL_VERSION);
        out << vote;
        BOOST_CHECK(out.str() == bytes);
    }
    // Votes on disk are read as before
    CDataStream ss = MakeVote(SER_DISK, 128);
    CGovernanceVote vote;
    BOOST_CHECK_NO_THROW(ss >> vote);
    BOOST_CHECK(ss.empty());
}

BOOST_AUTO_TEST_CASE(object_signature_size)
{
    for (size_t size : {0, 65, 96, 97}) {
        CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
        ss << uint256() << int{1} << int64_t{1700000000} << uint256S("2") << std::vector<unsigned char>(10, 0x20)
           << int{GOVERNANCE_OBJECT_PROPOSAL} << COutPoint() << std::vector<unsigned char>(size, 0xaa);
        CGovernanceObject object;
        if (size <= 96) {
            BOOST_CHECK_NO_THROW(ss >> object);
            BOOST_CHECK(ss.empty());
        } else {
            BOOST_CHECK_EXCEPTION(ss >> object, std::ios_base::failure, IsTooLarge);
        }
    }
}

BOOST_AUTO_TEST_CASE(object_data_depth)
{
    const size_t max{MAX_GOVERNANCE_DATA_DEPTH};
    for (size_t depth : {size_t{2}, size_t{3}, max - 1, max}) {
        CGovernanceObject object = MakeObject(MakeNested(depth));
        BOOST_CHECK(!object.IsDataTooDeep());
        BOOST_CHECK_EQUAL(object.GetJSONObject()["type"].get_int(), GOVERNANCE_OBJECT_TRIGGER);
    }
    for (size_t depth : {max + 1, 4 * max}) {
        CGovernanceObject object = MakeObject(MakeNested(depth));
        BOOST_CHECK(object.IsDataTooDeep());
        BOOST_CHECK_THROW(object.GetJSONObject(), std::runtime_error);
    }
    // Data that ends too early
    for (const std::string& part : {"[", "{\"x\":", "[[],"}) {
        std::string data;
        for (size_t i = 0; i <= max; ++i) data += part;
        BOOST_CHECK(MakeObject(data).IsDataTooDeep());
    }
    // Only open brackets outside of strings count
    std::string siblings{"[1"};
    for (size_t i = 0; i <= max; ++i) siblings += ",[],{}";
    for (const std::string& value : {siblings + "]", "\"" + std::string(max + 1, '[') + "\"", "\"\\\"" + std::string(max + 1, '{') + "\""}) {
        CGovernanceObject object = MakeObject("{\"type\":2,\"x\":" + value + "}");
        BOOST_CHECK(!object.IsDataTooDeep());
        BOOST_CHECK_EQUAL(object.GetJSONObject()["type"].get_int(), GOVERNANCE_OBJECT_TRIGGER);
    }
    BOOST_CHECK(MakeObject("[\"\\\\\"," + std::string(max, '[')).IsDataTooDeep());

    // An object from the RPC interface is parsed at once
    std::string error;
    const std::string deep = MakeNested(max + 1);
    BOOST_CHECK(!CGovernanceObject(uint256(), 1, 1700000000, uint256(), HexStr(deep.begin(), deep.end())).IsValidLocally(error, false));
    BOOST_CHECK_EQUAL(error, "Object data unparseable");
}

BOOST_AUTO_TEST_CASE(spork_signature_size)
{
    for (int type : {SER_NETWORK, SER_DISK}) {
        CDataStream good(type, PROTOCOL_VERSION);
        WriteSporkHeader(good);
        good << std::vector<unsigned char>(65, 0xaa);
        CSporkMessage spork;
        BOOST_CHECK_NO_THROW(good >> spork);
        BOOST_CHECK(good.empty());

        // The length is refused before any of the bytes are read
        for (uint64_t size : {uint64_t{66}, uint64_t{MAX_SIZE}}) {
            CDataStream bad(type, PROTOCOL_VERSION);
            WriteSporkHeader(bad);
            WriteCompactSize(bad, size);
            BOOST_CHECK_EXCEPTION(bad >> spork, std::ios_base::failure, IsTooLarge);
        }
    }
}

// The payments of a trigger are separated with "|". Empty parts are ignored.
BOOST_AUTO_TEST_CASE(split_payments)
{
    const std::vector<std::string> expected{"a", "bc", "d"};
    BOOST_CHECK(SplitBy("a|bc|d", "|") == expected);
    BOOST_CHECK(SplitBy("||a||bc|||d|", "|") == expected);
    BOOST_CHECK(SplitBy("", "|").empty());
    BOOST_CHECK(SplitBy("|||", "|").empty());

    const int64_t start{GetTimeMillis()};
    BOOST_CHECK(SplitBy("a|bc|d" + std::string(2000000, '|'), "|") == expected);
    BOOST_CHECK_LT(GetTimeMillis() - start, 30 * 1000);
}

// A vote for an unknown object is only kept if a masternode has signed it
BOOST_FIXTURE_TEST_CASE(unknown_parent_needs_masternode_vote, TestingSetup)
{
    CGovernanceVote vote(COutPoint(uint256S("1"), 0), uint256S("2"), VOTE_SIGNAL_FUNDING, VOTE_OUTCOME_YES);
    vote.SetSignature(std::vector<unsigned char>(CGovernanceVote::COMPACT_SIG_SIZE, 0xaa));
    BOOST_CHECK(!vote.IsValidForUnknownParent());

    CGovernanceManager manager;
    CGovernanceException exception;
    BOOST_CHECK(!manager.ProcessVoteAndRelay(vote, exception, *connman));
    BOOST_CHECK_EQUAL(exception.GetType(), GOVERNANCE_EXCEPTION_PERMANENT_ERROR);
    BOOST_CHECK_EQUAL(exception.GetNodePenalty(), 20);
}

BOOST_AUTO_TEST_SUITE_END()
