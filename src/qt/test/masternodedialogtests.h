// Copyright (c) 2026 The Dash Core developers
// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_QT_TEST_MASTERNODEDIALOGTESTS_H
#define BITCOIN_QT_TEST_MASTERNODEDIALOGTESTS_H

#include <QObject>
#include <QTest>

#include <memory>

struct MasternodeDialogTestSetup;

class MasternodeDialogTests : public QObject
{
    Q_OBJECT

public:
    MasternodeDialogTests();
    ~MasternodeDialogTests();

private:
    std::unique_ptr<MasternodeDialogTestSetup> m_setup;

private Q_SLOTS:
    void initTestCase();
    void operatorSecretValidation();
    void serviceRequestConstruction();
    void automaticFeeSource();
    void masternodePage();
    void errorsBeforeSending();
    void bringBackBannedMasternode();
    void errorsWhileSending();
    void dialogLifecycleAndSubmissionStates();
    void operatorKeySelection();
    void registrarRequestConstruction();
    void setNewOperatorKey();
    void secondRegistrarUpdate();
    void cleanupTestCase();
};

#endif // BITCOIN_QT_TEST_MASTERNODEDIALOGTESTS_H
