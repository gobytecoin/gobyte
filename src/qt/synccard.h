// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_QT_SYNCCARD_H
#define BITCOIN_QT_SYNCCARD_H

#include <QDateTime>
#include <QFrame>

QT_BEGIN_NAMESPACE
class QLabel;
class QProgressBar;
class QPushButton;
QT_END_NAMESPACE

/** Card on the overview page that shows the progress while the wallet catches up with the network. */
class SyncCard : public QFrame
{
    Q_OBJECT

public:
    explicit SyncCard(QWidget* parent = nullptr);

public Q_SLOTS:
    /** Show the state of the synchronization.
     * @param[in] block_date   Date of the last block the wallet knows
     * @param[in] progress     Progress of the verification, from 0 to 1
     * @param[in] remaining_ms Estimated time that is left, negative if it is unknown
     */
    void setProgress(const QDateTime& block_date, double progress, qint64 remaining_ms);

Q_SIGNALS:
    void detailsClicked();

private:
    QLabel* m_label_remaining;
    QLabel* m_label_info;
    QProgressBar* m_progress_bar;
    QPushButton* m_button_details;
};

#endif // BITCOIN_QT_SYNCCARD_H
