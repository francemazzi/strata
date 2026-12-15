QT += widgets network testlib
CONFIG += testcase c++20
TEMPLATE = app
TARGET = teststratasurvey
INCLUDEPATH += ../../../../src/app
SOURCES += teststratasurvey.cpp ../../../../src/app/stratasurvey.cpp
RESOURCES += ../../../../src/app/stratasurvey.qrc
