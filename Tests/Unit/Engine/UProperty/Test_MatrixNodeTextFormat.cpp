#include <gtest/gtest.h>

#include "rdk.h"
#include "../Core/Math/MDMatrix.h"
#include "../Core/Math/MMatrix.h"
#include "../Core/Serialize/USerStorageXML.h"

using namespace RDK;

namespace {

void ExpectCleanMatrixNodeText(const std::string& text)
{
    EXPECT_FALSE(text.empty());
    EXPECT_NE('\n', text.front());
    EXPECT_NE('\t', text.back());
}

} // namespace

TEST(MatrixNodeTextFormat, MDMatrixSaveProducesCleanNodeText)
{
    USerStorageXML storage;
    MDMatrix<double> matrix(2, 3);
    matrix(0, 0) = 1.5;
    matrix(0, 1) = 2.5;
    matrix(0, 2) = 3.5;
    matrix(1, 0) = 4.5;
    matrix(1, 1) = 5.5;
    matrix(1, 2) = 6.5;

    storage.Create("Matrix");
    storage << matrix;

    const std::string text = storage.GetNodeText();
    ExpectCleanMatrixNodeText(text);
    EXPECT_NE(text.find('\t'), std::string::npos);
    EXPECT_NE(text.find('\n'), std::string::npos);
    EXPECT_EQ(text.find('\n'), text.rfind('\n'));
}

TEST(MatrixNodeTextFormat, MDMatrixLegacyNodeTextStillLoads)
{
    USerStorageXML storage;
    storage.Create("Matrix");
    storage.SetNodeAttribute("Type", std::string("MDMatrix<") + typeid(double).name() + ">");
    storage.SetNodeAttribute("Rows", "2");
    storage.SetNodeAttribute("Cols", "3");
    storage.SetNodeText("\n1\t2\t3\t\n4\t5\t6\t");

    MDMatrix<double> matrix;
    storage >> matrix;

    EXPECT_EQ(matrix.GetRows(), 2);
    EXPECT_EQ(matrix.GetCols(), 3);
    EXPECT_DOUBLE_EQ(matrix(0, 0), 1.0);
    EXPECT_DOUBLE_EQ(matrix(0, 2), 3.0);
    EXPECT_DOUBLE_EQ(matrix(1, 0), 4.0);
    EXPECT_DOUBLE_EQ(matrix(1, 2), 6.0);
}

TEST(MatrixNodeTextFormat, MDMatrixEmptyIsEmptyText)
{
    USerStorageXML storage;
    MDMatrix<double> matrix(0, 0);

    storage.Create("Matrix");
    storage << matrix;

    EXPECT_TRUE(storage.GetNodeText().empty());
}

TEST(MatrixNodeTextFormat, MMatrixFixedSizeUsesCleanFormat)
{
    USerStorageXML storage;
    MMatrix<double, 2, 2> matrix;
    matrix.Data[0][0] = 1.0;
    matrix.Data[0][1] = 2.0;
    matrix.Data[1][0] = 3.0;
    matrix.Data[1][1] = 4.0;

    storage.Create("Matrix");
    storage << matrix;

    const std::string text = storage.GetNodeText();
    ExpectCleanMatrixNodeText(text);
}

TEST(MatrixNodeTextFormat, NormalizeMatrixPropertyTextStripsLegacyArtifacts)
{
    const std::string legacy = "\n1\t2\t3\t\n4\t5\t6\t";
    const std::string normalized = NormalizeMatrixPropertyText(legacy);
    ExpectCleanMatrixNodeText(normalized);
    EXPECT_EQ(normalized, "1\t2\t3\n4\t5\t6");
}

#include <clocale>


TEST(NumericXml, LocalesAndRepeatedRoundTrips)
{
    struct LocaleGuard {
        std::string original = std::setlocale(LC_NUMERIC, nullptr);
        ~LocaleGuard() { std::setlocale(LC_NUMERIC, original.c_str()); }
    } guard;
    for (const char *name : {"C", "Russian_Russia.1251", "ru_RU.UTF-8"}) {
        if (!std::setlocale(LC_NUMERIC, name)) continue;
        const std::string active = std::setlocale(LC_NUMERIC, nullptr);
        const std::vector<double> expected{0.01, 1e-9, -0.07, 0.000125, 1.2345678901234567};
        USerStorageXML xml;
        ASSERT_TRUE(xml.Create("Model"));
        xml.WriteFloat("TauM", 0.01);
        xml.WriteFloat("Cm", 1e-9);
        xml.AddNode("Vector");
        xml << expected;
        xml.SetNodeText("0,01 1.0e-9 -0,07 0.000125 1,2345678901234567");
        xml.SelectUp();
        for (int i=0; i<10; ++i) {
            std::string file;
            ASSERT_TRUE(xml.Save(file));
            USerStorageXML copy;
            ASSERT_TRUE(copy.Load(file, "Model"));
            EXPECT_EQ(copy.ReadFloat("TauM", -1.0), 0.01);
            EXPECT_EQ(copy.ReadFloat("Cm", -1.0), 1e-9);
            ASSERT_TRUE(copy.SelectNode("Vector"));
            std::vector<double> actual;
            copy >> actual;
            ASSERT_EQ(actual, expected);
            copy << actual;
            EXPECT_EQ(copy.GetNodeText().find(','), std::string::npos);
            copy.SelectUp();
            ASSERT_TRUE(copy.Save(file));
            ASSERT_TRUE(xml.Load(file, "Model"));
        }
        EXPECT_EQ(active, std::setlocale(LC_NUMERIC, nullptr));
    }
}

TEST(NumericXml, WholeTokensOnly)
{
    EXPECT_EQ(ParseFloatLocaleIndependent(" +1,25e-9 "), 1.25e-9);
    EXPECT_EQ(ParseFloatLocaleIndependent(L"-0,055"), -0.055);
    EXPECT_EQ(ParseFloatLocaleIndependent("1,2.3", -5.), -5.);
    EXPECT_EQ(ParseFloatLocaleIndependent("1e", -5.), -5.);
}

TEST(NumericXml, MatrixCommaAndFullPrecision)
{
    USerStorageXML xml;
    ASSERT_TRUE(xml.Create("Matrix"));
    xml.SetNodeAttribute("Rows","1");
    xml.SetNodeAttribute("Cols","3");
    xml.SetNodeText("0,0100000000000000002\t1,0e-9\t-0.12345678901234567");
    MDMatrix<double> values;
    xml >> values;
    ASSERT_EQ(values.GetCols(),3);
    EXPECT_EQ(values(0,0),0.01);
    EXPECT_EQ(values(0,1),1e-9);
    EXPECT_EQ(values(0,2),-0.12345678901234567);
    xml << values;
    EXPECT_EQ(xml.GetNodeText().find(','),std::string::npos);
    MDMatrix<double> copy;
    xml >> copy;
    for(int col=0; col<3; ++col) EXPECT_EQ(values(0,col),copy(0,col));
}

TEST(NumericXml, ReloadSameName)
{
    USerStorageXML xml;
    ASSERT_TRUE(xml.Load("<Value>0.01</Value>", "Value"));
    EXPECT_EQ(xml.GetNodeText(), "0.01");
    ASSERT_TRUE(xml.Load("<Value>1e-9</Value>", "Value"));
    EXPECT_EQ(xml.GetNodeText(), "1e-9");
}
