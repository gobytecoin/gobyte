// Copyright (c) 2011-2015 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_QT_OVERVIEWPAGE_H
#define BITCOIN_QT_OVERVIEWPAGE_H

#include <interfaces/wallet.h>

#include <QDateTime>
#include <QWidget>
#include <memory>

class ClientModel;
struct CoinJoinState;
class RecentTransactionsProxy;
class WalletModel;

namespace Ui {
    class OverviewPage;
}

QT_BEGIN_NAMESPACE
class QModelIndex;
QT_END_NAMESPACE

/** Overview ("home") page widget */
class OverviewPage : public QWidget
{
    Q_OBJECT

public:
    explicit OverviewPage(QWidget* parent = 0);
    ~OverviewPage();

    void setClientModel(ClientModel *clientModel);
    void setWalletModel(WalletModel *walletModel);
    void showOutOfSyncWarning(bool fShow);

public Q_SLOTS:
    /** Show how far the wallet is, see SyncCard::setProgress() */
    void setSyncProgress(const QDateTime& block_date, double progress, qint64 remaining_ms);
    void coinJoinStatus(bool fForce = false);
    void toggleCoinJoin();
    /** Calculate the progress of the mixing even if the overview page doesn't show it */
    void setCoinJoinDetails(bool details);
    void setBalance(const interfaces::WalletBalances& balances);

Q_SIGNALS:
    void transactionClicked(const QModelIndex &index);
    void showAllTransactionsClicked();
    void showMasternodesClicked();
    void outOfSyncWarningClicked();
    void coinJoinStateChanged(const CoinJoinState& state);

protected:
    bool eventFilter(QObject* object, QEvent* event) override;

private:
    QTimer *timer;
    Ui::OverviewPage *ui;
    ClientModel *clientModel;
    WalletModel *walletModel;
    interfaces::WalletBalances m_balances;
    int nDisplayUnit;
    bool fShowAdvancedCJUI;
    bool m_coinjoin_details{false};
    QTimer* m_table_timer;
    int cachedNumISLocks;
    int m_max_transactions{0};
    int m_shown_transactions{0};

    std::unique_ptr<RecentTransactionsProxy> filter;

    void SetupTransactionList(int nNumItems);
    void DisableCoinJoinCompletely();
    void updateCoinJoinStatus(bool fForce);
    void calculateCoinJoinProgress();
    /** Tell the CoinJoin page what this page shows */
    void notifyCoinJoinState();

private Q_SLOTS:
    void updateDisplayUnit();
    void updateCoinJoinProgress();
    void updateAdvancedCJUI(bool fShowAdvancedCJUI);
    void handleTransactionClicked(const QModelIndex &index);
    void updateAlerts(const QString &warnings);
    void updateWatchOnlyLabels(bool showWatchOnly);
    void handleOutOfSyncWarningClicks();
    /** Fit the rows and columns of the latest transactions into the available space */
    void updateTransactionTable();
};

#endif // BITCOIN_QT_OVERVIEWPAGE_H
