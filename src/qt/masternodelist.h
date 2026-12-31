#ifndef BITCOIN_QT_MASTERNODELIST_H
#define BITCOIN_QT_MASTERNODELIST_H

#include <primitives/transaction.h>
#include <sync.h>
#include <util.h>

#include <evo/deterministicmns.h>

#include <QMenu>
#include <QPointer>
#include <QTimer>
#include <QWidget>

#include <set>

#define MASTERNODELIST_UPDATE_SECONDS 3
#define MASTERNODELIST_FILTER_COOLDOWN_SECONDS 3

namespace Ui
{
class MasternodeList;
}

class ClientModel;
class MasternodeActionDialog;
class WalletModel;

namespace interfaces {
class Wallet;
} // namespace interfaces

QT_BEGIN_NAMESPACE
class QAction;
class QModelIndex;
QT_END_NAMESPACE

/** Masternode Manager page widget */
class MasternodeList : public QWidget
{
    Q_OBJECT

public:
    explicit MasternodeList(QWidget* parent = 0);
    ~MasternodeList();

    enum {
        COLUMN_NAME,
        COLUMN_SERVICE,
        COLUMN_STATUS,
        COLUMN_POSE,
        COLUMN_REGISTERED,
        COLUMN_LAST_PAYMENT,
        COLUMN_NEXT_PAYMENT,
        COLUMN_PAYOUT_ADDRESS,
        COLUMN_OPERATOR_REWARD,
        COLUMN_COLLATERAL_ADDRESS,
        COLUMN_OWNER_ADDRESS,
        COLUMN_VOTING_ADDRESS,
        COLUMN_PROTX_HASH,
    };

    void setClientModel(ClientModel* clientModel);
    void setWalletModel(WalletModel* walletModel);

    /** Whether the wallet holds the collateral or one of the keys of a masternode.
     * @param[in] collaterals Coins of the wallet that are collaterals, from interfaces::Wallet::listProTxCoins()
     */
    static bool isMyMasternode(interfaces::Wallet& wallet, const std::set<COutPoint>& collaterals, const CDeterministicMNCPtr& dmn);

public Q_SLOTS:
    void showMyMasternodes();

protected:
    void changeEvent(QEvent* event) override;

private:
    QMenu* contextMenuDIP3;
    QAction* m_action_update_service;
    QAction* m_action_update_registrar;
    QPointer<MasternodeActionDialog> m_dialog;
    int64_t nTimeFilterUpdatedDIP3;
    int64_t nTimeUpdatedDIP3;
    bool fFilterUpdatedDIP3;

    QTimer* timer;
    Ui::MasternodeList* ui;
    ClientModel* clientModel;
    WalletModel* walletModel;

    // Protects tableWidgetMasternodesDIP3
    CCriticalSection cs_dip3list;

    QString strCurrentFilterDIP3;

    bool mnListChanged;

    CDeterministicMNCPtr GetSelectedDIP3MN();
    QString getSelectedName() const;
    void openDialog(MasternodeActionDialog* dialog);

    void updateDIP3List();
    /** Label of an address of the masternode in the address book of the wallet, or an empty string */
    QString getName(const CDeterministicMNCPtr& dmn, const CTxDestination& payout, const CTxDestination& collateral) const;

Q_SIGNALS:
    void doubleClicked(const QModelIndex&);

private Q_SLOTS:
    void showContextMenuDIP3(const QPoint&);
    void on_filterLineEditDIP3_textChanged(const QString& strFilterIn);
    void on_buttonMyMasternodes_toggled(bool checked);

    void extraInfoDIP3_clicked();
    void copyProTxHash_clicked();
    void copyCollateralOutpoint_clicked();
    /** Open the dialog that updates the service of the selected masternode and brings it back if it is banned */
    void updateService_clicked();
    /** Open the dialog that changes the keys and the payout address of the selected masternode */
    void updateRegistrar_clicked();

    void handleMasternodeListChanged();
    /** Explain the state of the selected masternode below the list */
    void updateDetails();
    void updateDIP3ListScheduled();
};
#endif // BITCOIN_QT_MASTERNODELIST_H
