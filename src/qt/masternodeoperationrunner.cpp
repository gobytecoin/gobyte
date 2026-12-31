// Copyright (c) 2026 The Dash Core developers
// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <qt/masternodeoperationrunner.h>

#include <chainparams.h>
#include <interfaces/wallet.h>
#include <util.h>

#include <QMetaObject>

#include <exception>
#include <utility>

MasternodeOperationRunner::MasternodeOperationRunner(interfaces::Wallet& wallet, QObject* parent) :
    QObject(parent),
    m_wallet(wallet)
{
}

MasternodeOperationRunner::~MasternodeOperationRunner()
{
    shutdown();
}

bool MasternodeOperationRunner::updateMasternodeService(const ProviderUpdateServiceRequest& request, Callback callback)
{
    return run([this, request](Result& result) { m_wallet.updateMasternodeService(request, result.tx, result.error); }, std::move(callback));
}

bool MasternodeOperationRunner::updateMasternodeRegistrar(const ProviderUpdateRegistrarRequest& request, Callback callback)
{
    return run([this, request](Result& result) { m_wallet.updateMasternodeRegistrar(request, result.tx, result.error); }, std::move(callback));
}

bool MasternodeOperationRunner::run(std::function<void(Result&)> operation, Callback callback)
{
    if (m_busy) return false;
    m_busy = true;
    m_callback = std::move(callback);
    m_result = Result();
    m_thread = std::thread([this, operation] {
        RenameThread("gobyte-providertx");
        try {
            operation(m_result);
        } catch (const std::exception& e) {
            m_result.tx = nullptr;
            m_result.error.message = e.what();
        } catch (...) {
            m_result.tx = nullptr;
            m_result.error.message = "unknown error";
        }
        QMetaObject::invokeMethod(this, "deliver", Qt::QueuedConnection);
    });
    return true;
}

void MasternodeOperationRunner::deliver()
{
    // The result was already delivered if shutdown() was faster
    if (!m_busy) return;
    m_thread.join();
    m_busy = false;
    const Result result = std::move(m_result);
    const Callback callback = std::move(m_callback);
    // The callback may destroy this object, so don't touch it afterwards
    callback(result);
}

void MasternodeOperationRunner::shutdown()
{
    deliver();
}

QString MasternodeOperationRunner::errorText(const ProviderTxError& error)
{
    const QString details = QString::fromStdString(error.message);
    switch (error.code) {
    case ProviderTxErrorCode::NONE:
        break;
    case ProviderTxErrorCode::WALLET_LOCKED:
        return tr("The wallet is locked. Unlock it to send the update.");
    case ProviderTxErrorCode::MASTERNODE_NOT_FOUND:
        return tr("This masternode is not registered anymore.");
    case ProviderTxErrorCode::OPERATOR_KEY_MISMATCH:
        return tr("This operator secret key doesn't belong to this masternode.");
    case ProviderTxErrorCode::INVALID_OPERATOR_PAYOUT:
        return tr("The payout address of the operator is not valid.");
    case ProviderTxErrorCode::INVALID_PAYOUT:
        return tr("The payout address is not valid.");
    case ProviderTxErrorCode::UPDATE_PENDING:
        return tr("Another update of this masternode is not in a block yet. Wait for the next block, then try again.");
    case ProviderTxErrorCode::OWNER_KEY_MISSING:
        return tr("This wallet doesn't have the owner key of this masternode.");
    case ProviderTxErrorCode::INVALID_FEE_SOURCE:
    case ProviderTxErrorCode::NO_FEE_SOURCE:
        return tr("Choose an address that pays the fee.");
    case ProviderTxErrorCode::NO_FUNDS:
        return tr("This wallet has no coins on the address that pays the fee. Choose another address, or send a small amount to it first.");
    case ProviderTxErrorCode::INSUFFICIENT_FUNDS:
        return tr("There are not enough coins on the address that pays the fee. Choose another address, or send a small amount to it first.");
    case ProviderTxErrorCode::FUNDING_FAILED:
        return tr("The fee could not be paid: %1").arg(details);
    case ProviderTxErrorCode::CONSENSUS_REJECTED:
        if (error.reject_reason == "bad-protx-dup-addr") {
            return tr("Another masternode already uses this server address.");
        } else if (error.reject_reason == "bad-protx-ipaddr") {
            return tr("The server needs a public IPv4 address.");
        } else if (error.reject_reason == "bad-protx-ipaddr-port") {
            return Params().NetworkIDString() == CBaseChainParams::MAIN ? tr("The port of the server has to be %1.").arg(Params().GetDefaultPort()) : tr("This port is only allowed on the main network.");
        } else if (error.reject_reason == "bad-protx-dup-key") {
            return tr("Another masternode already uses this operator key.");
        } else if (error.reject_reason == "bad-protx-payee-reuse") {
            return tr("The payout address must be different from the owner address and the voting address.");
        } else if (error.reject_reason == "bad-protx-collateral-reuse") {
            return tr("The voting address must be different from the address of the collateral.");
        }
        break;
    case ProviderTxErrorCode::SIGNING_FAILED:
    case ProviderTxErrorCode::BROADCAST_FAILED:
        if (error.transaction_error == TransactionError::P2P_DISABLED) {
            return tr("The wallet has no connection to the network.");
        } else if (error.transaction_error == TransactionError::MISSING_INPUTS) {
            return tr("The coins for the fee were spent by another transaction. Try again.");
        } else if (error.transaction_error == TransactionError::ALREADY_IN_CHAIN) {
            return tr("This update is already in a block.");
        }
        // The mempool only allows one transaction for each address and operator key
        if (details.startsWith("protx-dup")) return tr("Another update with this address or this operator key is not in a block yet. Wait for the next block, then try again.");
        break;
    }
    return tr("The update could not be sent: %1").arg(details);
}
