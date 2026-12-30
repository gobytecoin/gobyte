// Copyright (c) 2026 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <qt/test/themetests.h>

#include <qt/guiutil.h>

#include <QFile>
#include <QRegularExpression>
#include <QSettings>

void ThemeTests::activeThemeTests()
{
    QSettings settings;
    settings.remove("theme");
    QCOMPARE(GUIUtil::getDefaultTheme(), QString("GBX Dark"));
    QCOMPARE(GUIUtil::getActiveTheme(), QString("GBX Dark"));

    // The names of older versions
    settings.setValue("theme", "Dark");
    QCOMPARE(GUIUtil::getActiveTheme(), QString("Default Dark"));
    settings.setValue("theme", "Light");
    QCOMPARE(GUIUtil::getActiveTheme(), QString("Default Light"));

    for (const QString& theme : GUIUtil::listThemes()) {
        settings.setValue("theme", theme);
        QCOMPARE(GUIUtil::getActiveTheme(), theme);
        QCOMPARE(GUIUtil::gobyteThemeActive(), theme != "Traditional");
    }

    settings.setValue("theme", "Unknown");
    QCOMPARE(GUIUtil::getActiveTheme(), QString("GBX Dark"));
    settings.remove("theme");
}

void ThemeTests::themeColorTests()
{
    // The colors are read with std::map::at(), which throws if a theme misses one
    QSettings settings;
    for (const QString& theme : GUIUtil::listThemes()) {
        settings.setValue("theme", theme);
        for (int color = 0; color <= static_cast<int>(GUIUtil::ThemedColor::SIDEBAR_ICON_ACTIVE); ++color) {
            QVERIFY(GUIUtil::getThemedQColor(static_cast<GUIUtil::ThemedColor>(color)).isValid());
        }
        for (int style = 0; style <= static_cast<int>(GUIUtil::ThemedStyle::TS_SECONDARY); ++style) {
            QVERIFY(!GUIUtil::getThemedStyleQString(static_cast<GUIUtil::ThemedStyle>(style)).isEmpty());
        }
    }
    settings.remove("theme");
}

void ThemeTests::styleSheetTests()
{
    const QRegularExpression image_regex("url\\(':?([^']+)'\\)");
    for (const QString& theme : GUIUtil::listThemes()) {
        QFile file(":css/" + theme);
        QVERIFY2(file.open(QFile::ReadOnly), qPrintable(theme));
        const QString css = QString::fromUtf8(file.readAll());
        QCOMPARE(css.count('{'), css.count('}'));

        // All images have to be part of the resources
        QRegularExpressionMatchIterator it = image_regex.globalMatch(css);
        while (it.hasNext()) {
            const QString image = ":" + it.next().captured(1);
            QVERIFY2(QFile::exists(image), qPrintable(theme + ": " + image));
        }
    }
}
