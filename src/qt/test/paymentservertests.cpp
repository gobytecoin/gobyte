// Copyright (c) 2009-2015 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <qt/test/paymentservertests.h>

#include <qt/optionsmodel.h>

#include <amount.h>
#include <chainparams.h>
#include <clientversion.h>
#include <interfaces/node.h>
#include <streams.h>
#include <utilstrencodings.h>

#include <QFileOpenEvent>
#include <QSignalSpy>
#include <QTemporaryFile>

void PaymentServerTests::paymentRequestsAreRefused()
{
    SelectParams(CBaseChainParams::MAIN);
    auto node = interfaces::MakeNode();
    OptionsModel optionsModel(*node);
    PaymentServer server(nullptr, false);
    server.setOptionsModel(&optionsModel);
    server.uiReady();

    RecipientCatcher sigCatcher;
    QObject::connect(&server, SIGNAL(receivedPaymentRequest(SendCoinsRecipient)),
        &sigCatcher, SLOT(getRecipient(SendCoinsRecipient)));
    QSignalSpy messages(&server, SIGNAL(message(QString, QString, unsigned int)));

    // A file, for example a payment request
    QTemporaryFile f;
    QVERIFY(f.open());
    f.write("payment request");
    f.close();
    QObject object;
    object.installEventFilter(&server);
    QFileOpenEvent event(f.fileName());
    QCoreApplication::sendEvent(&object, &event);
    QCOMPARE(messages.count(), 1);

    // A link that has only a payment request
    server.handleURIOrFile("gobyte:?r=https://example.com/request");
    QCOMPARE(messages.count(), 2);
    QVERIFY(sigCatcher.recipient.address.isEmpty());

    // Links with an address work, with and without a payment request
    const QString address("GewR828i8iGMafP4LPNZGjpFebZtv3hdCw");
    server.handleURIOrFile("gobyte:" + address + "?amount=2&r=https://example.com/request");
    QCOMPARE(sigCatcher.recipient.address, address);
    QCOMPARE(sigCatcher.recipient.amount, CAmount(2 * COIN));
    QVERIFY(sigCatcher.recipient.sPaymentRequest.empty());
    server.handleURIOrFile("gobyte:" + address + "?amount=3");
    QCOMPARE(sigCatcher.recipient.amount, CAmount(3 * COIN));
    QCOMPARE(messages.count(), 2);
}

void PaymentServerTests::storedPaymentRequestsAreKept()
{
    // A recipient with a payment request, as older versions wrote it to the wallet
    const std::string stored = "01000000" // nVersion
                               "0141"     // address "A"
                               "014c"     // label "L"
                               "00e1f50500000000" // amount
                               "014d"     // message "M"
                               "0412007801" // payment request, not a valid one
                               "0158";    // authenticated merchant "X"
    CDataStream in(ParseHex(stored), SER_DISK, CLIENT_VERSION);
    SendCoinsRecipient recipient;
    in >> recipient;
    QVERIFY(in.empty());
    QCOMPARE(recipient.address, QString("A"));
    QCOMPARE(recipient.label, QString("L"));
    QCOMPARE(recipient.amount, CAmount(1 * COIN));
    QCOMPARE(recipient.message, QString("M"));
    QCOMPARE(recipient.sPaymentRequest, std::string("\x12\x00\x78\x01", 4));
    QCOMPARE(recipient.authenticatedMerchant, QString("X"));

    // Writing it again must not lose anything
    CDataStream out(SER_DISK, CLIENT_VERSION);
    out << recipient;
    QCOMPARE(HexStr(out.begin(), out.end()), stored);
}

void RecipientCatcher::getRecipient(const SendCoinsRecipient& r)
{
    recipient = r;
}
