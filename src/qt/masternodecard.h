// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_QT_MASTERNODECARD_H
#define BITCOIN_QT_MASTERNODECARD_H

#include <QFrame>

class ClientModel;
class MasternodeRing;
class WalletModel;

QT_BEGIN_NAMESPACE
class QLabel;
class QPushButton;
class QTimer;
QT_END_NAMESPACE

/** Card on the overview page that shows how many masternodes of the wallet are enabled or banned.
 *  It stays hidden for wallets without masternodes.
 */
class MasternodeCard : public QFrame
{
    Q_OBJECT

public:
    explicit MasternodeCard(QWidget* parent = nullptr);

    void setClientModel(ClientModel* model);
    void setWalletModel(WalletModel* model);
    /** Tell the card if the wallet is still catching up, in which case the masternode list is outdated. */
    void setOutOfSync(bool out_of_sync);
    void setCounts(int enabled, int banned);

Q_SIGNALS:
    void showMasternodesClicked();

protected:
    void changeEvent(QEvent* event) override;

private:
    ClientModel* m_client_model{nullptr};
    WalletModel* m_wallet_model{nullptr};
    int m_enabled{0};
    int m_banned{0};
    bool m_out_of_sync{true};

    MasternodeRing* m_ring;
    QLabel* m_label_enabled;
    QLabel* m_label_banned;
    QLabel* m_label_syncing;
    QPushButton* m_button_show;
    QTimer* m_timer;

    void updateTexts();

private Q_SLOTS:
    void scheduleUpdate();
    void updateCounts();
};

#endif // BITCOIN_QT_MASTERNODECARD_H
