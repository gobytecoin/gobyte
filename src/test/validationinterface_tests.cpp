// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <consensus/validation.h>
#include <primitives/block.h>
#include <test/test_gobyte.h>
#include <validationinterface.h>

#include <atomic>
#include <future>
#include <memory>
#include <thread>

#include <boost/test/unit_test.hpp>

BOOST_FIXTURE_TEST_SUITE(validationinterface_tests, TestingSetup)

namespace {
struct Subscriber final : public CValidationInterface {
    std::promise<void>& m_called;
    std::shared_future<void> m_released;
    std::atomic<bool>& m_destroyed;
    bool& m_destroyed_during_call;

    Subscriber(std::promise<void>& called, std::shared_future<void> released, std::atomic<bool>& destroyed, bool& destroyed_during_call) :
        m_called(called), m_released(released), m_destroyed(destroyed), m_destroyed_during_call(destroyed_during_call) {}
    ~Subscriber() { m_destroyed = true; }

    void BlockChecked(const CBlock&, const CValidationState&) override
    {
        // The object may be gone when the wait is over, so don't use its members after that
        std::shared_future<void> released = m_released;
        std::atomic<bool>& destroyed = m_destroyed;
        bool& destroyed_during_call = m_destroyed_during_call;
        m_called.set_value();
        released.wait();
        destroyed_during_call = destroyed;
    }
};
} // namespace

// submitblock drops its object while another thread may still be calling it
BOOST_AUTO_TEST_CASE(shared_interface_lives_until_call_returns)
{
    std::promise<void> called;
    std::promise<void> released;
    std::atomic<bool> destroyed{false};
    bool destroyed_during_call{true};

    auto subscriber = std::make_shared<Subscriber>(called, released.get_future().share(), destroyed, destroyed_during_call);
    RegisterSharedValidationInterface(subscriber);

    std::thread notifier([] { GetMainSignals().BlockChecked(CBlock(), CValidationState()); });
    called.get_future().wait();
    UnregisterSharedValidationInterface(subscriber);
    subscriber.reset();
    released.set_value();
    notifier.join();

    BOOST_CHECK(!destroyed_during_call);
    BOOST_CHECK(destroyed);

    // It isn't called any more
    GetMainSignals().BlockChecked(CBlock(), CValidationState());
}

// The debug mode of libstdc++ before GCC 10 has a race of its own here. Boost
// keeps an iterator to its list of slots. When one thread assigns it while
// another one destroys an old copy of the list, the debug mode can take the
// iterator for a singular one and abort. Without the debug mode, the assignment
// only copies a pointer.
#if !defined(_GLIBCXX_DEBUG) || __GNUC__ >= 10
struct TestSubscriberNoop final : public CValidationInterface {
    void BlockChecked(const CBlock&, const CValidationState&) override {}
};

BOOST_AUTO_TEST_CASE(unregister_validation_interface_race)
{
    std::atomic<bool> generate{true};

    // Start thread to generate notifications
    std::thread gen{[&] {
        const CBlock block_dummy;
        const CValidationState state_dummy;
        while (generate) {
            GetMainSignals().BlockChecked(block_dummy, state_dummy);
        }
    }};

    // Start thread to consume notifications
    std::thread sub{[&] {
        for (int i = 0; i < 5000; i++) {
            auto sub = std::make_shared<TestSubscriberNoop>();
            RegisterSharedValidationInterface(sub);
            UnregisterSharedValidationInterface(sub);
        }
        // tell the other thread we are done
        generate = false;
    }};

    gen.join();
    sub.join();
    BOOST_CHECK(!generate);
}
#endif

BOOST_AUTO_TEST_SUITE_END()
