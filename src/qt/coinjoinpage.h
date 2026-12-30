// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_QT_COINJOINPAGE_H
#define BITCOIN_QT_COINJOINPAGE_H

#include <QString>
#include <QWidget>

#include <memory>

class ClientModel;
class TransactionListProxy;
class WalletModel;

QT_BEGIN_NAMESPACE
class QLabel;
class QModelIndex;
class QProgressBar;
class QPushButton;
class QSpinBox;
class QTableView;
QT_END_NAMESPACE

/** State of the mixing, as the overview page shows it */
struct CoinJoinState {
    QString status;
    QString status_tooltip;
    QString balance;
    QString goal;
    QString goal_tooltip;
    QString denominations;
    bool show_denominations{false};
    int progress{0};
    QString progress_tooltip;
    QString button;
    bool enabled{true};
};

/** Page with the options, the state and the transactions of the mixing.
 *  The overview page controls the mixing, including the automatic backups. This page only shows its state.
 */
class CoinJoinPage : public QWidget
{
    Q_OBJECT

public:
    explicit CoinJoinPage(QWidget* parent = nullptr);
    ~CoinJoinPage();

    void setClientModel(ClientModel* model);
    void setWalletModel(WalletModel* model);

public Q_SLOTS:
    void setState(const CoinJoinState& state);

Q_SIGNALS:
    void toggleClicked();
    void sendClicked();
    void transactionClicked(const QModelIndex& index);
    /** The page needs all details of the state while it is visible */
    void visibilityChanged(bool visible);

protected:
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private Q_SLOTS:
    void loadOptions();
    void saveOptions();
    void updateSaveButton();
    void updateDisplayUnit();

private:
    void setupTransactions();

    ClientModel* m_client_model{nullptr};
    WalletModel* m_wallet_model{nullptr};
    std::unique_ptr<TransactionListProxy> m_filter;

    QSpinBox* m_amount;
    QSpinBox* m_rounds;
    QPushButton* m_button_save;
    QLabel* m_label_status;
    QLabel* m_label_balance;
    QLabel* m_label_goal_text;
    QLabel* m_label_goal;
    QLabel* m_label_denominations_text;
    QLabel* m_label_denominations;
    QProgressBar* m_progress_bar;
    QPushButton* m_button_toggle;
    QTableView* m_transactions;
};

#endif // BITCOIN_QT_COINJOINPAGE_H
