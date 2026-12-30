// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <qt/synccard.h>

#include <qt/guiutil.h>

#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QProgressBar>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>

SyncCard::SyncCard(QWidget* parent) :
    QFrame(parent),
    m_label_remaining(new QLabel(this)),
    m_label_info(new QLabel(this)),
    m_progress_bar(new QProgressBar(this)),
    m_button_details(new QPushButton(tr("Details"), this))
{
    QLabel* title = new QLabel(tr("Catching up with the network"), this);
    title->setProperty("heading", "card");
    GUIUtil::setFont({title}, GUIUtil::FontWeight::Bold, 14);

    m_label_remaining->setObjectName("labelSyncRemaining");
    m_label_info->setObjectName("labelSyncInfo");
    m_label_info->setWordWrap(true);
    m_progress_bar->setObjectName("syncProgress");
    m_progress_bar->setRange(0, 1000); // permille
    m_progress_bar->setTextVisible(false);
    m_button_details->setObjectName("buttonSyncDetails");
    m_button_details->setProperty("link", true);
    m_button_details->setCursor(Qt::PointingHandCursor);
    connect(m_button_details, &QPushButton::clicked, this, &SyncCard::detailsClicked);

    QHBoxLayout* title_layout = new QHBoxLayout();
    title_layout->addWidget(title);
    title_layout->addStretch();
    title_layout->addWidget(m_label_remaining);
    title_layout->addSpacing(12);
    title_layout->addWidget(m_button_details);

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 14, 24, 14);
    layout->setSpacing(8);
    layout->addLayout(title_layout);
    layout->addWidget(m_progress_bar);
    layout->addWidget(m_label_info);

    setProgress(QDateTime(), 0, -1);
}

void SyncCard::setProgress(const QDateTime& block_date, double progress, qint64 remaining_ms)
{
    // Round down and never show 100%, because the card is hidden when the wallet is finished
    const int permille = static_cast<int>(std::max(0.0, std::min(0.999, progress)) * 1000);
    m_progress_bar->setValue(permille);
    const QString percent = QString::number(permille / 10.0, 'f', 1) + "%";
    m_label_remaining->setText(remaining_ms < 0 ? percent : tr("%1, about %2 left").arg(percent, GUIUtil::formatNiceTimeOffset(remaining_ms / 1000)));

    // The genesis block says nothing about the payments of the user
    QString info = tr("Your coins are safe.") + " ";
    if (block_date.isValid() && progress > 0) {
        info += tr("Payments after %1 show up as the wallet catches up. Their coins can't be sent yet.").arg(QLocale().toString(block_date.date(), QLocale::LongFormat));
    } else {
        info += tr("Your payments show up as the wallet catches up. Their coins can't be sent yet.");
    }
    m_label_info->setText(info);
}
