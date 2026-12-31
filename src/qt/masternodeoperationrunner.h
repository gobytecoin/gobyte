// Copyright (c) 2026 The Dash Core developers
// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_QT_MASTERNODEOPERATIONRUNNER_H
#define BITCOIN_QT_MASTERNODEOPERATIONRUNNER_H

#include <evo/providertx_service.h>
#include <primitives/transaction.h>

#include <QObject>
#include <QString>

#include <functional>
#include <thread>

namespace interfaces {
class Wallet;
} // namespace interfaces

/** Sends provider transactions outside of the GUI thread, because this waits for locks and for the wallet. */
class MasternodeOperationRunner : public QObject
{
    Q_OBJECT

public:
    struct Result {
        CTransactionRef tx; //!< The transaction that was sent, or nullptr after an error
        ProviderTxError error;
    };
    using Callback = std::function<void(const Result&)>;

    explicit MasternodeOperationRunner(interfaces::Wallet& wallet, QObject* parent = nullptr);
    ~MasternodeOperationRunner();

    /** Send a ProUpServTx.
     * @param[in] callback Gets the result in the GUI thread
     * @return false if another operation is still running
     */
    bool updateMasternodeService(const ProviderUpdateServiceRequest& request, Callback callback);
    /** Send a ProUpRegTx, see updateMasternodeService() */
    bool updateMasternodeRegistrar(const ProviderUpdateRegistrarRequest& request, Callback callback);

    bool isBusy() const { return m_busy; }
    /** Wait for a running operation and deliver its result right away, for when the owner gets destroyed */
    void shutdown();

    /** Explain an error to the user */
    static QString errorText(const ProviderTxError& error);

private Q_SLOTS:
    void deliver();

private:
    interfaces::Wallet& m_wallet;
    std::thread m_thread;
    bool m_busy{false};
    Callback m_callback;
    Result m_result; //!< Belongs to the thread while it is running

    bool run(std::function<void(Result&)> operation, Callback callback);
};

#endif // BITCOIN_QT_MASTERNODEOPERATIONRUNNER_H
