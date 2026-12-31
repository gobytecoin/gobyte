#include <qt/masternodelist.h>
#include <qt/forms/ui_masternodelist.h>

#include <qt/clientmodel.h>
#include <clientversion.h>
#include <coins.h>
#include <qt/guiutil.h>
#include <netbase.h>
#include <qt/masternodedialogs.h>
#include <qt/walletmodel.h>

#include <univalue.h>

#include <QHeaderView>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QTableWidgetItem>
#include <QtGui/QClipboard>

int GetOffsetFromUtc()
{
#if QT_VERSION < 0x050200
    const QDateTime dateTime1 = QDateTime::currentDateTime();
    const QDateTime dateTime2 = QDateTime(dateTime1.date(), dateTime1.time(), Qt::UTC);
    return dateTime1.secsTo(dateTime2);
#else
    return QDateTime::currentDateTime().offsetFromUtc();
#endif
}

template <typename T>
class CMasternodeListWidgetItem : public QTableWidgetItem
{
    T itemData;

public:
    explicit CMasternodeListWidgetItem(const QString& text, const T& data, int type = Type) :
        QTableWidgetItem(text, type),
        itemData(data) {}

    bool operator<(const QTableWidgetItem& other) const
    {
        return itemData < ((CMasternodeListWidgetItem*)&other)->itemData;
    }
};

MasternodeList::MasternodeList(QWidget* parent) :
    QWidget(parent),
    ui(new Ui::MasternodeList),
    clientModel(0),
    walletModel(0),
    fFilterUpdatedDIP3(true),
    nTimeFilterUpdatedDIP3(0),
    nTimeUpdatedDIP3(0),
    mnListChanged(true)
{
    ui->setupUi(this);

    GUIUtil::setFont({ui->labelTitle}, GUIUtil::FontWeight::Bold, 20);
    GUIUtil::setFont({ui->labelDetailsTitle}, GUIUtil::FontWeight::Bold, 14);
    ui->frameDetails->hide();

    GUIUtil::setFont({ui->label_count_2,
                      ui->countLabelDIP3
                     }, GUIUtil::FontWeight::Bold, 14);
    GUIUtil::setFont({ui->label_filter_2}, GUIUtil::FontWeight::Normal, 15);

    int columnNameWidth = 100;
    int columnAddressWidth = 220;
    int columnStatusWidth = 130;
    int columnPoSeScoreWidth = 110;
    int columnRegisteredWidth = 110;
    int columnLastPaidWidth = 100;
    int columnNextPaymentWidth = 140;
    int columnPayeeWidth = 130;
    int columnOperatorRewardWidth = 130;
    int columnCollateralWidth = 130;
    int columnOwnerWidth = 130;
    int columnVotingWidth = 130;

    ui->tableWidgetMasternodesDIP3->setColumnWidth(COLUMN_NAME, columnNameWidth);
    ui->tableWidgetMasternodesDIP3->setColumnWidth(COLUMN_SERVICE, columnAddressWidth);
    ui->tableWidgetMasternodesDIP3->setColumnWidth(COLUMN_STATUS, columnStatusWidth);
    ui->tableWidgetMasternodesDIP3->setColumnWidth(COLUMN_POSE, columnPoSeScoreWidth);
    ui->tableWidgetMasternodesDIP3->setColumnWidth(COLUMN_REGISTERED, columnRegisteredWidth);
    ui->tableWidgetMasternodesDIP3->setColumnWidth(COLUMN_LAST_PAYMENT, columnLastPaidWidth);
    ui->tableWidgetMasternodesDIP3->setColumnWidth(COLUMN_NEXT_PAYMENT, columnNextPaymentWidth);
    ui->tableWidgetMasternodesDIP3->setColumnWidth(COLUMN_PAYOUT_ADDRESS, columnPayeeWidth);
    ui->tableWidgetMasternodesDIP3->setColumnWidth(COLUMN_OPERATOR_REWARD, columnOperatorRewardWidth);
    ui->tableWidgetMasternodesDIP3->setColumnWidth(COLUMN_COLLATERAL_ADDRESS, columnCollateralWidth);
    ui->tableWidgetMasternodesDIP3->setColumnWidth(COLUMN_OWNER_ADDRESS, columnOwnerWidth);
    ui->tableWidgetMasternodesDIP3->setColumnWidth(COLUMN_VOTING_ADDRESS, columnVotingWidth);

    // The most important columns come first, the others are reached by scrolling
    QHeaderView* header = ui->tableWidgetMasternodesDIP3->horizontalHeader();
    int visual_index = 0;
    for (int column : {COLUMN_NAME, COLUMN_STATUS, COLUMN_SERVICE, COLUMN_LAST_PAYMENT, COLUMN_NEXT_PAYMENT}) {
        header->moveSection(header->visualIndex(column), visual_index++);
    }

    // dummy column for proTxHash
    // TODO use a proper table model for the MN list
    ui->tableWidgetMasternodesDIP3->insertColumn(COLUMN_PROTX_HASH);
    ui->tableWidgetMasternodesDIP3->setColumnHidden(COLUMN_PROTX_HASH, true);

    ui->tableWidgetMasternodesDIP3->setContextMenuPolicy(Qt::CustomContextMenu);

    ui->filterLineEditDIP3->setPlaceholderText(tr("Filter by any property (e.g. address or protx hash)"));

    QAction* copyProTxHashAction = new QAction(tr("Copy ProTx Hash"), this);
    QAction* copyCollateralOutpointAction = new QAction(tr("Copy Collateral Outpoint"), this);
    contextMenuDIP3 = new QMenu(this);
    contextMenuDIP3->addAction(copyProTxHashAction);
    contextMenuDIP3->addAction(copyCollateralOutpointAction);
    m_action_update_service = contextMenuDIP3->addAction(UpdateServiceDialog::actionText(false));
    m_action_update_service->setObjectName("actionUpdateService");
    connect(m_action_update_service, &QAction::triggered, this, &MasternodeList::updateService_clicked);
    m_action_update_registrar = contextMenuDIP3->addAction(UpdateRegistrarDialog::actionText(true));
    m_action_update_registrar->setObjectName("actionUpdateRegistrar");
    connect(m_action_update_registrar, &QAction::triggered, this, &MasternodeList::updateRegistrar_clicked);
    connect(ui->tableWidgetMasternodesDIP3, SIGNAL(customContextMenuRequested(const QPoint&)), this, SLOT(showContextMenuDIP3(const QPoint&)));
    connect(ui->tableWidgetMasternodesDIP3, SIGNAL(doubleClicked(QModelIndex)), this, SLOT(extraInfoDIP3_clicked()));
    connect(copyProTxHashAction, SIGNAL(triggered()), this, SLOT(copyProTxHash_clicked()));
    connect(copyCollateralOutpointAction, SIGNAL(triggered()), this, SLOT(copyCollateralOutpoint_clicked()));

    connect(ui->tableWidgetMasternodesDIP3, &QTableWidget::itemSelectionChanged, this, &MasternodeList::updateDetails);
    connect(ui->buttonDetails, &QPushButton::clicked, this, &MasternodeList::extraInfoDIP3_clicked);
    connect(ui->buttonCopyProTxHash, &QPushButton::clicked, this, &MasternodeList::copyProTxHash_clicked);
    connect(ui->buttonCopyCollateral, &QPushButton::clicked, this, &MasternodeList::copyCollateralOutpoint_clicked);
    connect(ui->buttonUpdateService, &QPushButton::clicked, this, &MasternodeList::updateService_clicked);
    connect(ui->buttonUpdateRegistrar, &QPushButton::clicked, this, &MasternodeList::updateRegistrar_clicked);
    ui->buttonSetOperatorKey->setText(UpdateRegistrarDialog::actionText(false));
    connect(ui->buttonSetOperatorKey, &QPushButton::clicked, this, &MasternodeList::updateRegistrar_clicked);

    timer = new QTimer(this);
    connect(timer, SIGNAL(timeout()), this, SLOT(updateDIP3ListScheduled()));
    timer->start(1000);

    GUIUtil::updateFonts();
}

MasternodeList::~MasternodeList()
{
    delete ui;
}

void MasternodeList::setClientModel(ClientModel* model)
{
    this->clientModel = model;
    if (model) {
        // try to update list when masternode count changes
        connect(clientModel, SIGNAL(masternodeListChanged()), this, SLOT(handleMasternodeListChanged()));
    }
}

void MasternodeList::setWalletModel(WalletModel* model)
{
    this->walletModel = model;
}

void MasternodeList::showContextMenuDIP3(const QPoint& point)
{
    QTableWidgetItem* item = ui->tableWidgetMasternodesDIP3->itemAt(point);
    if (item) contextMenuDIP3->exec(QCursor::pos());
}

void MasternodeList::handleMasternodeListChanged()
{
    LOCK(cs_dip3list);
    mnListChanged = true;
}

void MasternodeList::updateDIP3ListScheduled()
{
    TRY_LOCK(cs_dip3list, fLockAcquired);
    if (!fLockAcquired) return;

    if (!clientModel || clientModel->node().shutdownRequested()) {
        return;
    }

    // To prevent high cpu usage update only once in MASTERNODELIST_FILTER_COOLDOWN_SECONDS seconds
    // after filter was last changed unless we want to force the update.
    if (fFilterUpdatedDIP3) {
        int64_t nSecondsToWait = nTimeFilterUpdatedDIP3 - GetTime() + MASTERNODELIST_FILTER_COOLDOWN_SECONDS;
        ui->countLabelDIP3->setText(tr("Please wait...") + " " + QString::number(nSecondsToWait));

        if (nSecondsToWait <= 0) {
            updateDIP3List();
            fFilterUpdatedDIP3 = false;
        }
    } else if (mnListChanged) {
        int64_t nMnListUpdateSecods = clientModel->masternodeSync().isBlockchainSynced() ? MASTERNODELIST_UPDATE_SECONDS : MASTERNODELIST_UPDATE_SECONDS * 10;
        int64_t nSecondsToWait = nTimeUpdatedDIP3 - GetTime() + nMnListUpdateSecods;

        if (nSecondsToWait <= 0) {
            updateDIP3List();
            mnListChanged = false;
        }
    }
}

bool MasternodeList::isMyMasternode(interfaces::Wallet& wallet, const std::set<COutPoint>& collaterals, const CDeterministicMNCPtr& dmn)
{
    return collaterals.count(dmn->collateralOutpoint) ||
           wallet.isSpendable(dmn->pdmnState->keyIDOwner) ||
           wallet.isSpendable(dmn->pdmnState->keyIDVoting) ||
           wallet.isSpendable(dmn->pdmnState->scriptPayout) ||
           wallet.isSpendable(dmn->pdmnState->scriptOperatorPayout);
}

QString MasternodeList::getName(const CDeterministicMNCPtr& dmn, const CTxDestination& payout, const CTxDestination& collateral) const
{
    if (!walletModel) return QString();
    for (const CTxDestination& dest : {payout, collateral, CTxDestination(dmn->pdmnState->keyIDOwner), CTxDestination(dmn->pdmnState->keyIDVoting)}) {
        std::string name;
        if (IsValidDestination(dest) && walletModel->wallet().getAddress(dest, &name) && !name.empty()) {
            return QString::fromStdString(name);
        }
    }
    return QString();
}

/** A colored dot, like on the overview page */
static QIcon StatusIcon(GUIUtil::ThemedColor color)
{
    QPixmap pixmap(32, 32);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(GUIUtil::getThemedQColor(color));
    painter.drawEllipse(6, 6, 20, 20);
    return QIcon(pixmap);
}

void MasternodeList::updateDIP3List()
{
    if (!clientModel || clientModel->node().shutdownRequested()) {
        return;
    }

    auto mnList = clientModel->getMasternodeList();
    std::map<uint256, CTxDestination> mapCollateralDests;

    {
        // Get all UTXOs for each MN collateral in one go so that we can reduce locking overhead for cs_main
        // We also do this outside of the below Qt list update loop to reduce cs_main locking time to a minimum
        mnList.ForEachMN(false, [&](const CDeterministicMNCPtr& dmn) {
            CTxDestination collateralDest;
            Coin coin;
            if (clientModel->node().getUnspentOutput(dmn->collateralOutpoint, coin) && ExtractDestination(coin.out.scriptPubKey, collateralDest)) {
                mapCollateralDests.emplace(dmn->proTxHash, collateralDest);
            }
        });
    }

    LOCK(cs_dip3list);

    // The list is filled again after each block, so keep the selection and the position
    QTableWidget* table = ui->tableWidgetMasternodesDIP3;
    const QModelIndexList selected = table->selectionModel()->selectedRows(COLUMN_PROTX_HASH);
    const QString selected_hash = selected.isEmpty() ? QString() : selected.at(0).data().toString();
    const int scroll_x = table->horizontalScrollBar()->value();
    const int scroll_y = table->verticalScrollBar()->value();
    // Don't update the details for each step
    const QSignalBlocker blocker(table);

    const QIcon icon_enabled = StatusIcon(GUIUtil::ThemedColor::GREEN);
    const QIcon icon_banned = StatusIcon(GUIUtil::ThemedColor::ORANGE);

    QString strToFilter;
    ui->countLabelDIP3->setText(tr("Updating..."));
    ui->tableWidgetMasternodesDIP3->setSortingEnabled(false);
    ui->tableWidgetMasternodesDIP3->clearContents();
    ui->tableWidgetMasternodesDIP3->setRowCount(0);

    nTimeUpdatedDIP3 = GetTime();

    auto projectedPayees = mnList.GetProjectedMNPayees(mnList.GetValidMNsCount());
    std::map<uint256, int> nextPayments;
    for (size_t i = 0; i < projectedPayees.size(); i++) {
        const auto& dmn = projectedPayees[i];
        nextPayments.emplace(dmn->proTxHash, mnList.GetHeight() + (int)i + 1);
    }

    std::set<COutPoint> setOutpts;
    if (walletModel && ui->buttonMyMasternodes->isChecked()) {
        std::vector<COutPoint> vOutpts;
        walletModel->wallet().listProTxCoins(vOutpts);
        for (const auto& outpt : vOutpts) {
            setOutpts.emplace(outpt);
        }
    }

    mnList.ForEachMN(false, [&](const CDeterministicMNCPtr& dmn) {
        if (walletModel && ui->buttonMyMasternodes->isChecked()) {
            if (!isMyMasternode(walletModel->wallet(), setOutpts, dmn)) return;
        }
        // populate list
        // Address, Protocol, Status, Active Seconds, Last Seen, Pub Key
        auto addr_key = dmn->pdmnState->addr.GetKey();
        QByteArray addr_ba(reinterpret_cast<const char*>(addr_key.data()), addr_key.size());
        QTableWidgetItem* addressItem = new CMasternodeListWidgetItem<QByteArray>(QString::fromStdString(dmn->pdmnState->addr.ToString()), addr_ba);
        // The filter still finds the names of the states that the RPC commands use
        const bool banned = mnList.IsMNPoSeBanned(dmn);
        const QString strStatus = mnList.IsMNValid(dmn) ? tr("ENABLED") : (banned ? tr("POSE_BANNED") : tr("UNKNOWN"));
        QTableWidgetItem* statusItem = new QTableWidgetItem(mnList.IsMNValid(dmn) ? tr("Enabled") : (banned ? tr("Banned") : tr("UNKNOWN")));
        statusItem->setIcon(banned ? icon_banned : icon_enabled);
        QTableWidgetItem* PoSeScoreItem = new CMasternodeListWidgetItem<int>(QString::number(dmn->pdmnState->nPoSePenalty), dmn->pdmnState->nPoSePenalty);
        QTableWidgetItem* registeredItem = new CMasternodeListWidgetItem<int>(QString::number(dmn->pdmnState->nRegisteredHeight), dmn->pdmnState->nRegisteredHeight);
        QTableWidgetItem* lastPaidItem = new CMasternodeListWidgetItem<int>(QString::number(dmn->pdmnState->nLastPaidHeight), dmn->pdmnState->nLastPaidHeight);

        QString strNextPayment = "UNKNOWN";
        int nNextPayment = 0;
        if (nextPayments.count(dmn->proTxHash)) {
            nNextPayment = nextPayments[dmn->proTxHash];
            strNextPayment = QString::number(nNextPayment);
        }
        // A banned masternode gets no payments
        QTableWidgetItem* nextPaymentItem = new CMasternodeListWidgetItem<int>(banned && nNextPayment == 0 ? tr("None") : strNextPayment, nNextPayment);

        CTxDestination payeeDest;
        QString payeeStr = tr("UNKNOWN");
        if (ExtractDestination(dmn->pdmnState->scriptPayout, payeeDest)) {
            payeeStr = QString::fromStdString(EncodeDestination(payeeDest));
        }
        QTableWidgetItem* payeeItem = new QTableWidgetItem(payeeStr);

        QString operatorRewardStr = tr("NONE");
        if (dmn->nOperatorReward) {
            operatorRewardStr = QString::number(dmn->nOperatorReward / 100.0, 'f', 2) + "% ";

            if (dmn->pdmnState->scriptOperatorPayout != CScript()) {
                CTxDestination operatorDest;
                if (ExtractDestination(dmn->pdmnState->scriptOperatorPayout, operatorDest)) {
                    operatorRewardStr += tr("to %1").arg(QString::fromStdString(EncodeDestination(operatorDest)));
                } else {
                    operatorRewardStr += tr("to UNKNOWN");
                }
            } else {
                operatorRewardStr += tr("but not claimed");
            }
        }
        QTableWidgetItem* operatorRewardItem = new CMasternodeListWidgetItem<uint16_t>(operatorRewardStr, dmn->nOperatorReward);

        QString collateralStr = tr("UNKNOWN");
        auto collateralDestIt = mapCollateralDests.find(dmn->proTxHash);
        if (collateralDestIt != mapCollateralDests.end()) {
            collateralStr = QString::fromStdString(EncodeDestination(collateralDestIt->second));
        }
        QTableWidgetItem* collateralItem = new QTableWidgetItem(collateralStr);

        QTableWidgetItem* nameItem = new QTableWidgetItem(getName(dmn, payeeDest, collateralDestIt != mapCollateralDests.end() ? collateralDestIt->second : CTxDestination()));

        QString ownerStr = QString::fromStdString(EncodeDestination(dmn->pdmnState->keyIDOwner));
        QTableWidgetItem* ownerItem = new QTableWidgetItem(ownerStr);

        QString votingStr = QString::fromStdString(EncodeDestination(dmn->pdmnState->keyIDVoting));
        QTableWidgetItem* votingItem = new QTableWidgetItem(votingStr);

        QTableWidgetItem* proTxHashItem = new QTableWidgetItem(QString::fromStdString(dmn->proTxHash.ToString()));

        if (strCurrentFilterDIP3 != "") {
            strToFilter = nameItem->text() + " " +
                          addressItem->text() + " " +
                          statusItem->text() + " " +
                          strStatus + " " +
                          PoSeScoreItem->text() + " " +
                          registeredItem->text() + " " +
                          lastPaidItem->text() + " " +
                          strNextPayment + " " +
                          nextPaymentItem->text() + " " +
                          payeeItem->text() + " " +
                          operatorRewardItem->text() + " " +
                          collateralItem->text() + " " +
                          ownerItem->text() + " " +
                          votingItem->text() + " " +
                          proTxHashItem->text();
            if (!strToFilter.contains(strCurrentFilterDIP3)) {
                qDeleteAll(std::initializer_list<QTableWidgetItem*>{nameItem, addressItem, statusItem, PoSeScoreItem, registeredItem, lastPaidItem, nextPaymentItem, payeeItem, operatorRewardItem, collateralItem, ownerItem, votingItem, proTxHashItem});
                return;
            }
        }

        ui->tableWidgetMasternodesDIP3->insertRow(0);
        ui->tableWidgetMasternodesDIP3->setItem(0, COLUMN_NAME, nameItem);
        ui->tableWidgetMasternodesDIP3->setItem(0, COLUMN_SERVICE, addressItem);
        ui->tableWidgetMasternodesDIP3->setItem(0, COLUMN_STATUS, statusItem);
        ui->tableWidgetMasternodesDIP3->setItem(0, COLUMN_POSE, PoSeScoreItem);
        ui->tableWidgetMasternodesDIP3->setItem(0, COLUMN_REGISTERED, registeredItem);
        ui->tableWidgetMasternodesDIP3->setItem(0, COLUMN_LAST_PAYMENT, lastPaidItem);
        ui->tableWidgetMasternodesDIP3->setItem(0, COLUMN_NEXT_PAYMENT, nextPaymentItem);
        ui->tableWidgetMasternodesDIP3->setItem(0, COLUMN_PAYOUT_ADDRESS, payeeItem);
        ui->tableWidgetMasternodesDIP3->setItem(0, COLUMN_OPERATOR_REWARD, operatorRewardItem);
        ui->tableWidgetMasternodesDIP3->setItem(0, COLUMN_COLLATERAL_ADDRESS, collateralItem);
        ui->tableWidgetMasternodesDIP3->setItem(0, COLUMN_OWNER_ADDRESS, ownerItem);
        ui->tableWidgetMasternodesDIP3->setItem(0, COLUMN_VOTING_ADDRESS, votingItem);
        ui->tableWidgetMasternodesDIP3->setItem(0, COLUMN_PROTX_HASH, proTxHashItem);
    });

    ui->countLabelDIP3->setText(QString::number(ui->tableWidgetMasternodesDIP3->rowCount()));
    ui->tableWidgetMasternodesDIP3->setSortingEnabled(true);

    if (!selected_hash.isEmpty()) {
        for (int row = 0; row < table->rowCount(); ++row) {
            if (table->item(row, COLUMN_PROTX_HASH)->text() == selected_hash) {
                table->selectRow(row);
                break;
            }
        }
    }
    table->horizontalScrollBar()->setValue(scroll_x);
    table->verticalScrollBar()->setValue(scroll_y);
    updateDetails();
}

void MasternodeList::on_filterLineEditDIP3_textChanged(const QString& strFilterIn)
{
    strCurrentFilterDIP3 = strFilterIn;
    nTimeFilterUpdatedDIP3 = GetTime();
    fFilterUpdatedDIP3 = true;
    ui->countLabelDIP3->setText(tr("Please wait...") + " " + QString::number(MASTERNODELIST_FILTER_COOLDOWN_SECONDS));
}

void MasternodeList::on_buttonMyMasternodes_toggled(bool checked)
{
    // no cooldown
    nTimeFilterUpdatedDIP3 = GetTime() - MASTERNODELIST_FILTER_COOLDOWN_SECONDS;
    fFilterUpdatedDIP3 = true;
}

CDeterministicMNCPtr MasternodeList::GetSelectedDIP3MN()
{
    if (!clientModel) {
        return nullptr;
    }

    std::string strProTxHash;
    {
        LOCK(cs_dip3list);

        QItemSelectionModel* selectionModel = ui->tableWidgetMasternodesDIP3->selectionModel();
        QModelIndexList selected = selectionModel->selectedRows();

        if (selected.count() == 0) return nullptr;

        QModelIndex index = selected.at(0);
        int nSelectedRow = index.row();
        strProTxHash = ui->tableWidgetMasternodesDIP3->item(nSelectedRow, COLUMN_PROTX_HASH)->text().toStdString();
    }

    uint256 proTxHash;
    proTxHash.SetHex(strProTxHash);

    auto mnList = clientModel->getMasternodeList();
    return mnList.GetMN(proTxHash);
}

void MasternodeList::showMyMasternodes()
{
    ui->buttonMyMasternodes->setChecked(true);
}

void MasternodeList::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
    // The list and the details contain colors of the theme
    if (event->type() == QEvent::StyleChange) handleMasternodeListChanged();
}

void MasternodeList::updateDetails()
{
    const QTableWidget* table = ui->tableWidgetMasternodesDIP3;
    const QModelIndexList selected = table->selectionModel()->selectedRows();
    ui->frameDetails->setVisible(!selected.isEmpty());
    if (selected.isEmpty()) return;

    const int row = selected.at(0).row();
    const QString name = table->item(row, COLUMN_NAME)->text();
    const QString service = table->item(row, COLUMN_SERVICE)->text();
    ui->labelDetailsTitle->setText((name.isEmpty() ? service : name + ", " + service).toHtmlEscaped());

    auto dmn = GetSelectedDIP3MN();
    const bool banned = dmn && dmn->pdmnState->IsBanned();
    // Without an operator key, an update of the service neither works nor brings the masternode back
    const bool can_update = walletModel && dmn && HasOperatorKey(*dmn);
    ui->buttonUpdateService->setVisible(can_update);
    ui->buttonUpdateService->setText(UpdateServiceDialog::actionText(banned));
    m_action_update_service->setVisible(can_update);
    m_action_update_service->setText(UpdateServiceDialog::actionText(banned));

    // Only the owner can change the keys. A masternode without an operator key gets the main button for it.
    const bool is_owner = walletModel && dmn && HasOwnerKey(walletModel->wallet(), *dmn);
    const bool has_operator_key = dmn && HasOperatorKey(*dmn);
    ui->buttonUpdateRegistrar->setVisible(is_owner && has_operator_key);
    ui->buttonSetOperatorKey->setVisible(is_owner && !has_operator_key);
    m_action_update_registrar->setVisible(is_owner);
    m_action_update_registrar->setText(UpdateRegistrarDialog::actionText(has_operator_key));

    if (banned) {
        QString help;
        if (has_operator_key) {
            help = tr("Get the server running and synced first. Then click \"%1\".").arg(UpdateServiceDialog::actionText(true));
        } else if (is_owner) {
            help = tr("Its operator key was revoked. Click \"%1\" first. After that, get the server running with the new key, and bring the masternode back here.").arg(UpdateRegistrarDialog::actionText(false));
        } else {
            help = tr("Its operator key was revoked. The owner has to set a new one first, in the wallet with the owner key. After that, get the server running with the new key, and bring the masternode back here.");
        }
        ui->labelDetailsText->setText(QString("<span style='color:%1;'>%2</span><br/>%3")
                                          .arg(GUIUtil::getThemedQColor(GUIUtil::ThemedColor::ORANGE).name())
                                          .arg(tr("The network banned this masternode, so it earns nothing."))
                                          .arg(help));
    } else {
        ui->labelDetailsText->setText(tr("Payout Address") + ": " + table->item(row, COLUMN_PAYOUT_ADDRESS)->text());
    }
}

QString MasternodeList::getSelectedName() const
{
    const QModelIndexList selected = ui->tableWidgetMasternodesDIP3->selectionModel()->selectedRows(COLUMN_NAME);
    return selected.isEmpty() ? QString() : selected.at(0).data().toString();
}

void MasternodeList::openDialog(MasternodeActionDialog* dialog)
{
    // Not with exec(), because this page is destroyed together with the dialog if the wallet is closed
    m_dialog = dialog;
    m_dialog->setAttribute(Qt::WA_DeleteOnClose);
    m_dialog->open();
}

void MasternodeList::updateService_clicked()
{
    auto dmn = GetSelectedDIP3MN();
    if (!dmn || !walletModel || !HasOperatorKey(*dmn) || m_dialog) {
        return;
    }
    openDialog(new UpdateServiceDialog(walletModel, dmn, getSelectedName(), this));
}

void MasternodeList::updateRegistrar_clicked()
{
    auto dmn = GetSelectedDIP3MN();
    if (!dmn || !walletModel || !HasOwnerKey(walletModel->wallet(), *dmn) || m_dialog) {
        return;
    }
    openDialog(new UpdateRegistrarDialog(walletModel, dmn, getSelectedName(), this));
}

void MasternodeList::extraInfoDIP3_clicked()
{
    auto dmn = GetSelectedDIP3MN();
    if (!dmn) {
        return;
    }

    UniValue json(UniValue::VOBJ);
    dmn->ToJson(json);

    // Title of popup window
    QString strWindowtitle = tr("Additional information for DIP3 Masternode %1").arg(QString::fromStdString(dmn->proTxHash.ToString()));
    QString strText = QString::fromStdString(json.write(2));

    QMessageBox::information(this, strWindowtitle, strText);
}

void MasternodeList::copyProTxHash_clicked()
{
    auto dmn = GetSelectedDIP3MN();
    if (!dmn) {
        return;
    }

    QApplication::clipboard()->setText(QString::fromStdString(dmn->proTxHash.ToString()));
}

void MasternodeList::copyCollateralOutpoint_clicked()
{
    auto dmn = GetSelectedDIP3MN();
    if (!dmn) {
        return;
    }

    QApplication::clipboard()->setText(QString::fromStdString(dmn->collateralOutpoint.ToStringShort()));
}
