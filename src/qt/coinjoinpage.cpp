// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <qt/coinjoinpage.h>

#include <interfaces/node.h>
#include <interfaces/wallet.h>
#include <qt/clientmodel.h>
#include <qt/guiutil.h>
#include <qt/optionsmodel.h>
#include <qt/transactionlistproxy.h>
#include <qt/transactionrecord.h>
#include <qt/transactiontablemodel.h>
#include <qt/walletmodel.h>

#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QSpinBox>
#include <QTableView>
#include <QVBoxLayout>

namespace {
/** The limits are the same as in the options dialog */
constexpr int MIN_AMOUNT{2};
constexpr int MAX_AMOUNT{2000};
constexpr int MIN_ROUNDS{2};
constexpr int MAX_ROUNDS{16};

QFrame* CreateCard(const QString& title, QVBoxLayout*& layout, QWidget* parent)
{
    QFrame* card = new QFrame(parent);
    card->setProperty("card", true);
    layout = new QVBoxLayout(card);
    layout->setContentsMargins(24, 16, 24, 16);
    layout->setSpacing(10);
    QLabel* label = new QLabel(title, card);
    label->setProperty("heading", "card");
    GUIUtil::setFont({label}, GUIUtil::FontWeight::Bold, 14);
    layout->addWidget(label);
    return card;
}
} // namespace

CoinJoinPage::CoinJoinPage(QWidget* parent) :
    QWidget(parent),
    m_amount(new QSpinBox(this)),
    m_rounds(new QSpinBox(this)),
    m_button_save(new QPushButton(tr("Save"), this)),
    m_label_status(new QLabel(this)),
    m_label_balance(new QLabel(this)),
    m_label_goal_text(new QLabel(tr("Goal:"), this)),
    m_label_goal(new QLabel(this)),
    m_label_denominations_text(new QLabel(tr("Submitted Denom:"), this)),
    m_label_denominations(new QLabel(this)),
    m_progress_bar(new QProgressBar(this)),
    m_button_toggle(new QPushButton(this)),
    m_transactions(new QTableView(this))
{
    setObjectName("CoinJoinPage");

    QLabel* title = new QLabel("CoinJoin", this);
    title->setProperty("heading", "page");
    GUIUtil::setFont({title}, GUIUtil::FontWeight::Bold, 20);
    QPushButton* button_send = new QPushButton(tr("Send mixed coins"), this);
    button_send->setObjectName("buttonSendMixed");
    button_send->setProperty("secondary", true);
    connect(button_send, &QPushButton::clicked, this, &CoinJoinPage::sendClicked);
    QHBoxLayout* title_layout = new QHBoxLayout();
    title_layout->addWidget(title);
    title_layout->addStretch();
    title_layout->addWidget(button_send);

    QLabel* info = new QLabel(tr("CoinJoin mixes your coins with the coins of other people, so it is harder to follow where they came from. It needs other people who mix at the same time."), this);
    info->setWordWrap(true);

    // Options
    QVBoxLayout* options_layout;
    QFrame* options_card = CreateCard(tr("Mixing options"), options_layout, this);
    m_amount->setObjectName("mixingAmount");
    m_amount->setRange(MIN_AMOUNT, MAX_AMOUNT);
    m_amount->setSingleStep(10);
    m_amount->setToolTip(tr("This amount acts as a threshold to turn off mixing once it's reached."));
    m_rounds->setObjectName("mixingRounds");
    m_rounds->setRange(MIN_ROUNDS, MAX_ROUNDS);
    m_rounds->setToolTip(tr("This setting determines the amount of individual masternodes that an input will be mixed through.<br/>More rounds of mixing gives a higher degree of privacy, but also costs more in fees."));
    m_button_save->setObjectName("buttonSaveMixing");
    QLabel* label_amount = new QLabel(tr("Target balance"), options_card);
    label_amount->setBuddy(m_amount);
    QLabel* label_rounds = new QLabel(tr("Mixing rounds"), options_card);
    label_rounds->setBuddy(m_rounds);
    QGridLayout* options_grid = new QGridLayout();
    options_grid->setHorizontalSpacing(16);
    options_grid->addWidget(label_amount, 0, 0);
    options_grid->addWidget(label_rounds, 0, 1);
    options_grid->addWidget(m_amount, 1, 0);
    options_grid->addWidget(m_rounds, 1, 1);
    options_grid->setColumnStretch(0, 3);
    options_grid->setColumnStretch(1, 2);
    options_layout->addLayout(options_grid);
    options_layout->addWidget(m_button_save, 0, Qt::AlignLeft);
    options_layout->addStretch();
    connect(m_amount, static_cast<void (QSpinBox::*)(int)>(&QSpinBox::valueChanged), this, &CoinJoinPage::updateSaveButton);
    connect(m_rounds, static_cast<void (QSpinBox::*)(int)>(&QSpinBox::valueChanged), this, &CoinJoinPage::updateSaveButton);
    connect(m_button_save, &QPushButton::clicked, this, &CoinJoinPage::saveOptions);

    // State
    QVBoxLayout* state_layout;
    QFrame* state_card = CreateCard(tr("Status"), state_layout, this);
    m_label_status->setObjectName("labelMixingStatus");
    m_label_balance->setObjectName("labelMixingBalance");
    m_label_goal->setObjectName("labelMixingGoal");
    m_label_denominations->setObjectName("labelMixingDenominations");
    m_progress_bar->setObjectName("mixingProgress");
    m_progress_bar->setRange(0, 100);
    m_progress_bar->setTextVisible(false);
    m_button_toggle->setObjectName("buttonToggleMixing");
    // As on the overview page, the space key must not start or stop the mixing
    m_button_toggle->setFocusPolicy(Qt::NoFocus);
    QGridLayout* state_grid = new QGridLayout();
    state_grid->setVerticalSpacing(8);
    int row = 0;
    for (const auto& widgets : {std::make_pair(new QLabel(tr("Status:"), state_card), m_label_status),
                                std::make_pair(new QLabel(tr("%1 Balance").arg("CoinJoin") + ":", state_card), m_label_balance),
                                std::make_pair(m_label_goal_text, m_label_goal),
                                std::make_pair(m_label_denominations_text, m_label_denominations)}) {
        state_grid->addWidget(widgets.first, row, 0);
        state_grid->addWidget(widgets.second, row, 1, Qt::AlignRight);
        ++row;
    }
    state_grid->setColumnStretch(1, 1);
    state_layout->addLayout(state_grid);
    state_layout->addWidget(m_progress_bar);
    state_layout->addWidget(m_button_toggle, 0, Qt::AlignLeft);
    state_layout->addStretch();
    connect(m_button_toggle, &QPushButton::clicked, this, &CoinJoinPage::toggleClicked);

    // Transactions
    QVBoxLayout* transactions_layout;
    QFrame* transactions_card = CreateCard(tr("Mixing transactions"), transactions_layout, this);
    m_transactions->setObjectName("mixingTransactions");
    m_transactions->setProperty("list", true);
    m_transactions->setAlternatingRowColors(true);
    m_transactions->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_transactions->setSelectionMode(QAbstractItemView::SingleSelection);
    m_transactions->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_transactions->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_transactions->setShowGrid(false);
    m_transactions->setTabKeyNavigation(false);
    m_transactions->setWordWrap(false);
    m_transactions->verticalHeader()->hide();
    m_transactions->verticalHeader()->setDefaultSectionSize(32);
    transactions_layout->addWidget(m_transactions);
    connect(m_transactions, &QTableView::clicked, [this](const QModelIndex& index) {
        if (m_filter) Q_EMIT transactionClicked(m_filter->mapToSource(index));
    });

    QHBoxLayout* cards_layout = new QHBoxLayout();
    cards_layout->setSpacing(16);
    cards_layout->addWidget(options_card, 1);
    cards_layout->addWidget(state_card, 1);

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 4, 16, 4);
    layout->setSpacing(12);
    layout->addLayout(title_layout);
    layout->addWidget(info);
    layout->addLayout(cards_layout);
    layout->addWidget(transactions_card, 1);

    setState(CoinJoinState());
    updateSaveButton();
    GUIUtil::updateFonts();
}

CoinJoinPage::~CoinJoinPage()
{
}

void CoinJoinPage::setClientModel(ClientModel* model)
{
    m_client_model = model;
}

void CoinJoinPage::setWalletModel(WalletModel* model)
{
    m_wallet_model = model;
    if (!model || !model->getOptionsModel()) return;

    loadOptions();
    connect(model->getOptionsModel(), &OptionsModel::coinJoinAmountChanged, this, &CoinJoinPage::loadOptions);
    connect(model->getOptionsModel(), &OptionsModel::coinJoinRoundsChanged, this, &CoinJoinPage::loadOptions);
    connect(model->getOptionsModel(), &OptionsModel::displayUnitChanged, this, &CoinJoinPage::updateDisplayUnit);
    if (isVisible()) setupTransactions();
}

void CoinJoinPage::setState(const CoinJoinState& state)
{
    m_label_status->setText(state.status);
    m_label_status->setToolTip(state.status_tooltip);
    m_label_balance->setText(state.balance);
    m_label_goal->setText(state.goal);
    m_label_goal->setToolTip(state.goal_tooltip);
    // The goal is unknown until the wallet has caught up
    m_label_goal_text->setVisible(!state.goal.isEmpty());
    m_label_goal->setVisible(!state.goal.isEmpty());
    m_progress_bar->setVisible(!state.goal.isEmpty());
    m_label_denominations->setText(state.denominations);
    m_label_denominations_text->setVisible(state.show_denominations);
    m_label_denominations->setVisible(state.show_denominations);
    m_progress_bar->setValue(state.progress);
    m_progress_bar->setToolTip(state.progress_tooltip);
    m_button_toggle->setText(state.button);
    m_button_toggle->setEnabled(state.enabled);
}

void CoinJoinPage::loadOptions()
{
    if (!m_wallet_model) return;
    const OptionsModel* options = m_wallet_model->getOptionsModel();
    m_amount->setValue(options->data(options->index(OptionsModel::CoinJoinAmount), Qt::EditRole).toInt());
    m_rounds->setValue(options->data(options->index(OptionsModel::CoinJoinRounds), Qt::EditRole).toInt());
    updateSaveButton();
}

void CoinJoinPage::saveOptions()
{
    if (!m_wallet_model) return;
    // Each change loads all options again, so read both values first
    const int amount = m_amount->value();
    const int rounds = m_rounds->value();
    OptionsModel* options = m_wallet_model->getOptionsModel();
    options->setData(options->index(OptionsModel::CoinJoinAmount), amount, Qt::EditRole);
    options->setData(options->index(OptionsModel::CoinJoinRounds), rounds, Qt::EditRole);

    // The options are for all wallets, see OptionsDialog::on_okButton_clicked()
    if (m_client_model) {
        for (auto& wallet : m_client_model->node().getWallets()) {
            wallet->coinJoin().resetCachedBlocks();
            wallet->markDirty();
        }
    }
}

void CoinJoinPage::updateSaveButton()
{
    bool changed{false};
    if (m_wallet_model) {
        const OptionsModel* options = m_wallet_model->getOptionsModel();
        changed = m_amount->value() != options->data(options->index(OptionsModel::CoinJoinAmount), Qt::EditRole).toInt() ||
                  m_rounds->value() != options->data(options->index(OptionsModel::CoinJoinRounds), Qt::EditRole).toInt();
    }
    m_button_save->setEnabled(changed);
}

void CoinJoinPage::updateDisplayUnit()
{
    m_transactions->viewport()->update();
}

void CoinJoinPage::setupTransactions()
{
    // Sorting all transactions of a big wallet takes time, so wait until the list is needed
    if (m_filter || !m_wallet_model || !m_wallet_model->getTransactionTableModel()) return;

    m_filter.reset(new TransactionListProxy());
    m_filter->setTypeFilter(TransactionFilterProxy::TYPE(TransactionRecord::CoinJoinMixing) |
                            TransactionFilterProxy::TYPE(TransactionRecord::CoinJoinCollateralPayment) |
                            TransactionFilterProxy::TYPE(TransactionRecord::CoinJoinMakeCollaterals) |
                            TransactionFilterProxy::TYPE(TransactionRecord::CoinJoinCreateDenominations));
    m_filter->setSourceModel(m_wallet_model->getTransactionTableModel());
    m_filter->setDynamicSortFilter(true);
    m_filter->setSortRole(Qt::EditRole);
    m_filter->sort(TransactionTableModel::Date, Qt::DescendingOrder);
    m_transactions->setModel(m_filter.get());

    QHeaderView* header = m_transactions->horizontalHeader();
    header->hideSection(TransactionTableModel::Status);
    header->hideSection(TransactionTableModel::Watchonly);
    header->hideSection(TransactionTableModel::ToAddress);
    header->setSectionsClickable(false);
    header->setHighlightSections(false);
    header->setStretchLastSection(false);
    header->setSectionResizeMode(QHeaderView::ResizeToContents);
    header->setSectionResizeMode(TransactionTableModel::Type, QHeaderView::Stretch);
}

void CoinJoinPage::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    setupTransactions();
    Q_EMIT visibilityChanged(true);
}

void CoinJoinPage::hideEvent(QHideEvent* event)
{
    QWidget::hideEvent(event);
    Q_EMIT visibilityChanged(false);
}
