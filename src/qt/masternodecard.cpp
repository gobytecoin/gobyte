// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <qt/masternodecard.h>

#include <qt/clientmodel.h>
#include <qt/guiutil.h>
#include <qt/masternodelist.h>
#include <qt/walletmodel.h>

#include <evo/deterministicmns.h>
#include <interfaces/node.h>
#include <interfaces/wallet.h>
#include <primitives/transaction.h>

#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QTimer>
#include <QVBoxLayout>

#include <set>
#include <vector>

/** The list can change several times in a row, so wait a moment and update once. */
static const int UPDATE_DELAY_MS = 1000;

/** Ring with one part for the enabled and one for the banned masternodes, and their total in the middle. */
class MasternodeRing : public QWidget
{
public:
    explicit MasternodeRing(QWidget* parent) : QWidget(parent)
    {
        setFixedSize(120, 120);
    }

    void setCounts(int enabled, int banned)
    {
        m_enabled = enabled;
        m_banned = banned;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        const int total = m_enabled + m_banned;
        if (total == 0) return;

        const int pen_width = 7;
        const int margin = pen_width / 2 + 1;
        const QRect ring = rect().adjusted(margin, margin, -margin, -margin);
        // Angles are in 1/16 of a degree. They start at the top and go clockwise, which is negative in Qt.
        const int full = 360 * 16;
        const int gap = m_enabled > 0 && m_banned > 0 ? 5 * 16 : 0;
        const int enabled_span = full * m_enabled / total;

        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto draw_part = [&](GUIUtil::ThemedColor color, int start, int span) {
            if (span <= 0) return;
            painter.setPen(QPen(GUIUtil::getThemedQColor(color), pen_width, Qt::SolidLine, Qt::FlatCap));
            painter.drawArc(ring, 90 * 16 - start, -span);
        };
        // Always keep a visible part, also for one banned masternode of a hundred
        draw_part(GUIUtil::ThemedColor::GREEN, 0, m_enabled > 0 ? std::max(enabled_span - gap, 16) : 0);
        draw_part(GUIUtil::ThemedColor::ORANGE, enabled_span, m_banned > 0 ? std::max(full - enabled_span - gap, 16) : 0);

        painter.setPen(GUIUtil::getThemedQColor(GUIUtil::ThemedColor::DEFAULT));
        painter.setFont(GUIUtil::getFont(GUIUtil::FontWeight::Bold, false, 20));
        painter.drawText(rect(), Qt::AlignCenter, QString::number(total));
    }

private:
    int m_enabled{0};
    int m_banned{0};
};

MasternodeCard::MasternodeCard(QWidget* parent) :
    QFrame(parent),
    m_ring(new MasternodeRing(this)),
    m_label_enabled(new QLabel(this)),
    m_label_banned(new QLabel(this)),
    m_label_syncing(new QLabel(tr("Their status shows once the wallet has caught up."), this)),
    m_button_show(new QPushButton(tr("Show masternodes"), this)),
    m_timer(new QTimer(this))
{
    QLabel* label_title = new QLabel(tr("My masternodes"), this);
    GUIUtil::setFont({label_title}, GUIUtil::FontWeight::Bold, 14);
    m_label_syncing->setWordWrap(true);
    m_button_show->setProperty("link", true);
    m_button_show->setCursor(Qt::PointingHandCursor);

    QVBoxLayout* text_layout = new QVBoxLayout();
    text_layout->setSpacing(8);
    text_layout->addStretch();
    text_layout->addWidget(label_title);
    text_layout->addWidget(m_label_enabled);
    text_layout->addWidget(m_label_banned);
    text_layout->addWidget(m_label_syncing);
    text_layout->addWidget(m_button_show, 0, Qt::AlignLeft);
    text_layout->addStretch();

    QHBoxLayout* layout = new QHBoxLayout(this);
    layout->setContentsMargins(24, 18, 24, 18);
    layout->setSpacing(24);
    layout->addWidget(m_ring);
    layout->addLayout(text_layout, 1);

    m_timer->setSingleShot(true);
    connect(m_timer, &QTimer::timeout, this, &MasternodeCard::updateCounts);
    connect(m_button_show, &QPushButton::clicked, this, &MasternodeCard::showMasternodesClicked);

    updateTexts();
}

void MasternodeCard::setClientModel(ClientModel* model)
{
    m_client_model = model;
    if (model) {
        connect(model, &ClientModel::masternodeListChanged, this, &MasternodeCard::scheduleUpdate);
    }
    scheduleUpdate();
}

void MasternodeCard::setWalletModel(WalletModel* model)
{
    m_wallet_model = model;
    if (model) {
        connect(model, &WalletModel::balanceChanged, this, &MasternodeCard::scheduleUpdate);
    }
    scheduleUpdate();
}

void MasternodeCard::setOutOfSync(bool out_of_sync)
{
    if (m_out_of_sync == out_of_sync) return;
    m_out_of_sync = out_of_sync;
    updateTexts();
    scheduleUpdate();
}

void MasternodeCard::setCounts(int enabled, int banned)
{
    m_enabled = enabled;
    m_banned = banned;
    m_ring->setCounts(enabled, banned);
    updateTexts();
}

void MasternodeCard::changeEvent(QEvent* event)
{
    QFrame::changeEvent(event);
    // The texts contain colors of the theme
    if (event->type() == QEvent::StyleChange) updateTexts();
}

void MasternodeCard::updateTexts()
{
    const auto status_text = [](GUIUtil::ThemedColor color, const QString& text) {
        return QString("<span style='color:%1;'>&#9679;</span>&nbsp; %2").arg(GUIUtil::getThemedQColor(color).name(), text);
    };
    m_label_enabled->setText(status_text(GUIUtil::ThemedColor::GREEN, tr("Enabled: %1").arg(m_enabled)));
    m_label_banned->setText(status_text(GUIUtil::ThemedColor::ORANGE, tr("Banned: %1").arg(m_banned)));

    m_ring->setVisible(!m_out_of_sync);
    m_label_enabled->setVisible(!m_out_of_sync);
    m_label_banned->setVisible(!m_out_of_sync && m_banned > 0);
    m_label_syncing->setVisible(m_out_of_sync);
    // The page with the masternodes only exists if it was switched on in the options at the start
    static const bool page_exists = QSettings().value("fShowMasternodesTab").toBool();
    m_button_show->setVisible(!m_out_of_sync && page_exists && QSettings().value("fShowMasternodesTab").toBool());

    setVisible(m_enabled + m_banned > 0);
}

void MasternodeCard::scheduleUpdate()
{
    if (!m_timer->isActive()) m_timer->start(UPDATE_DELAY_MS);
}

void MasternodeCard::updateCounts()
{
    if (!m_client_model || !m_wallet_model || m_client_model->node().shutdownRequested()) return;

    std::vector<COutPoint> outpoints;
    if (!m_wallet_model->wallet().tryListProTxCoins(outpoints)) {
        // Don't block the GUI, for example during a rescan of the wallet
        scheduleUpdate();
        return;
    }
    const std::set<COutPoint> collaterals(outpoints.begin(), outpoints.end());

    int enabled{0};
    int banned{0};
    const CDeterministicMNList mn_list = m_client_model->getMasternodeList();
    mn_list.ForEachMN(false, [&](const CDeterministicMNCPtr& dmn) {
        if (!MasternodeList::isMyMasternode(m_wallet_model->wallet(), collaterals, dmn)) return;
        if (mn_list.IsMNPoSeBanned(dmn)) {
            ++banned;
        } else {
            ++enabled;
        }
    });
    if (enabled != m_enabled || banned != m_banned) setCounts(enabled, banned);
}
