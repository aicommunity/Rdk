#include <gtest/gtest.h>

#include "rdk.h"
#include "../Core/Math/MDMatrix.h"
#include "../Core/Math/MDVector.h"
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

TEST(NumericXml, ExactIntegersAndAttributes)
{
    USerStorageXML xml;
    ASSERT_TRUE(xml.Load("\xef\xbb\xbf<?xml version=\"1.0\"?><r><v a=\"1\" b=\"3\">4294967295</v><v a=\"2\">-2147483648</v></r>", "r"));
    EXPECT_EQ(xml.ReadUnsigned("v", 0u), 4294967295u);
    EXPECT_EQ(xml.ReadInteger("v", 1, 0), std::numeric_limits<int>::min());
    ASSERT_TRUE(xml.SelectNode("v",0));
    EXPECT_EQ(xml.GetNodeAttribute("a"), "1");
    xml.SetNodeAttribute("b","4");
    EXPECT_EQ(xml.GetNodeAttribute("b"), "4");
    xml.DelNodeAttribute("a");
    EXPECT_TRUE(xml.GetNodeAttribute("a").empty());
    xml.SetNodeAttribute("a","5");
    EXPECT_EQ(xml.GetNodeAttribute("a"), "5");
    xml.SelectUp();
    ASSERT_TRUE(xml.SelectNode("v",1));
    EXPECT_EQ(xml.GetNodeAttribute("a"), "2");
    xml.SetNodeText("18446744073709551615");
    unsigned long long value = 0;
    USimpleFromStorage(xml,value);
    EXPECT_EQ(value, std::numeric_limits<unsigned long long>::max());
    for (auto bad : {"-1","18446744073709551616","1x","+-2"}) {
        xml.SetNodeText(bad);
        USimpleFromStorage(xml,value);
        EXPECT_EQ(value, std::numeric_limits<unsigned long long>::max());
    }
}

TEST(NumericXml, RejectPartialArrays)
{
    USerStorageXML xml;
    ASSERT_TRUE(xml.Create("m"));
    xml.SetNodeAttribute("Size","3");
    xml.SetNodeAttribute("Rows","1");
    xml.SetNodeAttribute("Cols","3");
    for (auto bad : {"1 2","1 2 3x","1 2 3 4","1 2 1e500","1 2 1e-500","1 2 nan","1 2 -inf"}) {
        xml.SetNodeText(bad);
        std::vector<double> v{19};
        xml >> v;
        EXPECT_EQ(v,std::vector<double>({19}));
        double a[3]={5,6,7};
        xml >> a;
        EXPECT_EQ(a[0],5);
        MDMatrix<double> m;
        m.Assign(1,1,7.);
        xml >> m;
        ASSERT_EQ(m.GetCols(),1);
        EXPECT_EQ(m(0,0),7.);
    }
    xml.SetNodeText("1 2 3");
    xml.SetNodeAttribute("Size","-1");
    std::vector<int> v{9};
    xml >> v;
    EXPECT_EQ(v,std::vector<int>({9}));
}

TEST(MatrixNodeTextFormat, ReshapeCableGridInPlace)
{
    MDMatrix<double> grid;
    grid.Assign(160,27,0.);
    for(int i=0;i<160;i++)
        for(int j=0;j<27;j++) grid(i,j)=100*i+j;
    const auto *allocation=grid.Data;
    grid.Resize(637,4,-1.);
    ASSERT_EQ(allocation,grid.Data);
    for(int i=0;i<637;i++)
        for(int j=0;j<4;j++) ASSERT_EQ(grid(i,j), i<160 ? 100*i+j : -1.);
    grid.Resize(160,27,0.5);
    for(int i=0;i<160;i++)
        for(int j=0;j<27;j++) ASSERT_EQ(grid(i,j), j<4 ? 100*i+j : 0.5);
    grid.Resize(0,27);
    grid.Resize(2,3,7.);
    EXPECT_EQ(grid(0,0),7.);
    EXPECT_EQ(grid(1,2),7.);
    grid.Resize(2,0);
    grid.Resize(2,3,9.);
    EXPECT_EQ(grid(0,0),9.);
    EXPECT_EQ(grid(1,2),9.);
}

TEST(MatrixNodeTextFormat, UnsignedByteUsesDecimalXmlText)
{
    for (unsigned int i = 0; i <= 255; ++i) {
        USerStorageXML storage;
        storage.Create("Byte");
        storage << static_cast<unsigned char>(i);
        ASSERT_EQ(std::to_string(i), storage.GetNodeText());
        unsigned char value = static_cast<unsigned char>(255 - i);
        storage >> value;
        ASSERT_EQ(i, static_cast<unsigned int>(value));
    }
    for (const char* text : {"-1", "256", "7x", ""}) {
        USerStorageXML storage;
        storage.Create("Byte");
        storage.SetNodeText(text);
        unsigned char value = 42;
        storage >> value;
        EXPECT_EQ(42, value) << text;
    }
}

TEST(MatrixNodeTextFormat, InvalidShapePreservesValuesAndReportsFailure)
{
    const double values[] = {7., 8., 9., 10.};
    for (const MMatrixSize& size : {MMatrixSize(-1, 2), MMatrixSize(2, -1), MMatrixSize(-1, -1)}) {
        MDMatrix<double> matrix(2, 2, values);
        const auto* allocation = matrix.Data;
        MMatrixBase& base = matrix;
        EXPECT_FALSE(base.Resize(size));
        const double replacement[] = {4., 3., 2., 1.};
        matrix.Assign(size[0], size[1], 0.);
        EXPECT_EQ(values[0], matrix.Data[0]);
        matrix.Assign(size[0], size[1], replacement);
        EXPECT_EQ(values[1], matrix.Data[1]);
        matrix.Assign(size[0], size[1], static_cast<const void*>(replacement));
        ASSERT_EQ(allocation, matrix.Data);
        ASSERT_EQ(2, matrix.GetRows());
        ASSERT_EQ(2, matrix.GetCols());
        for (int i = 0; i < 4; ++i) EXPECT_EQ(values[i], matrix.Data[i]);
    }
}

TEST(MatrixNodeTextFormat, ZeroDimensionsAreValidAndReusable)
{
    MDMatrix<double> matrix(2, 2, 3.);
    EXPECT_FALSE(matrix.Resize(MMatrixSize(std::vector<int>{2, 2, 1})));
    EXPECT_TRUE(matrix.Resize(MMatrixSize(0, 3)));
    EXPECT_EQ(0, matrix.GetRows());
    EXPECT_EQ(3, matrix.GetCols());
    matrix.Assign(2, 0, static_cast<const double*>(nullptr));
    EXPECT_EQ(2, matrix.GetRows());
    EXPECT_EQ(0, matrix.GetCols());
    const double values[] = {1., 2., 3., 4.};
    matrix.Assign(2, 2, values);
    for (int i = 0; i < 4; ++i) EXPECT_EQ(values[i], matrix.Data[i]);
}

TEST(NumericXml, DynamicVectorShapeAndCoordinates)
{
    MDVector<double> triple(0.01, 1.e-9, -0.07);
    ASSERT_EQ(3, triple.GetRows());
    EXPECT_EQ(0.01, triple(0));
    EXPECT_EQ(1.e-9, triple(1));
    EXPECT_EQ(-0.07, triple(2));

    MDVector<double> v(0.01, 1.e-9, -0.07, 1.2345678901234567);
    const double original[] = {0.01, 1.e-9, -0.07, 1.2345678901234567};
    const double replacement[] = {1., 2., 3., 4.};
    const auto* address = v.Data;
    MMatrixBase& base = v;
    EXPECT_FALSE(base.Resize(MMatrixSize(std::vector<int>{-1})));
    EXPECT_FALSE(base.Resize(MMatrixSize(2, 2)));
    v.Assign(-1, 0.);
    v.Assign(-1, replacement);
    v.Assign(-1, static_cast<const void*>(replacement));
    ASSERT_EQ(address, v.Data);
    ASSERT_EQ(4, v.GetRows());
    for (int i=0; i<4; ++i) EXPECT_EQ(original[i], v(i));

    for (int cycle=0; cycle<3; ++cycle) {
        USerStorageXML xml;
        ASSERT_TRUE(xml.Create("Vector"));
        xml << v;
        std::string text;
        ASSERT_TRUE(xml.Save(text));
        USerStorageXML copy;
        ASSERT_TRUE(copy.Load(text, "Vector"));
        ASSERT_TRUE(base.Resize(MMatrixSize(std::vector<int>{0})));
        ASSERT_EQ(0, v.GetRows());
        copy >> v;
        ASSERT_EQ(4, v.GetRows());
        for (int i=0; i<4; ++i) EXPECT_EQ(original[i], v(i));
        copy.SetNodeText("1 2 3 bad");
        copy >> v;
        ASSERT_EQ(4, v.GetRows());
        for (int i=0; i<4; ++i) EXPECT_EQ(original[i], v(i));
    }
}

TEST(XmlFragment, RejectWrongRootWithoutDeletingValues)
{
    for (bool clear : {false,true}) {
        USerStorageXML xml;
        ASSERT_TRUE(xml.Load("<Model><Cell id=\"7\"><TauM>0.01</TauM><Cm>1e-9</Cm></Cell></Model>", "Model"));
        ASSERT_TRUE(xml.SelectNode("Cell"));
        EXPECT_EQ(xml.GetNodeAttribute("id"), "7");
        std::string before, after;
        ASSERT_TRUE(xml.Save(before));
        EXPECT_FALSE(xml.LoadToNode("<Other/>", "Expected", clear));
        ASSERT_TRUE(xml.Save(after));
        EXPECT_EQ(after, before);
        EXPECT_EQ(xml.GetNodeName(), "Cell");
        EXPECT_EQ(xml.GetNodeAttribute("id"), "7");
        EXPECT_EQ(xml.ReadString("TauM", ""), "0.01");
        EXPECT_EQ(xml.ReadString("Cm", ""), "1e-9");
    }
}

TEST(XmlFragment, EmptyInputPreservesChildren)
{
    for (const char* text : {"", "\xef\xbb\xbf", "   "}) {
        USerStorageXML xml;
        ASSERT_TRUE(xml.Load("<Model><Value>1</Value></Model>", "Model"));
        EXPECT_FALSE(xml.LoadToNode(text, "", true));
        EXPECT_EQ(xml.ReadString("Value", ""), "1");
    }
}

TEST(XmlFragment, BomAndDeclarationReplaceOnlyChildren)
{
    USerStorageXML xml;
    ASSERT_TRUE(xml.Load("<Model id=\"9\"><Old/></Model>", "Model"));
    ASSERT_TRUE(xml.LoadToNode("\xef\xbb\xbf<?xml version=\"1.0\"?><New><00>1e-9</00></New>", "New", true));
    EXPECT_EQ(xml.GetNodeAttribute("id"), "9");
    EXPECT_EQ(xml.GetNumNodes(), 1);
    ASSERT_TRUE(xml.SelectNode("New"));
    EXPECT_EQ(xml.ReadString("00", ""), "1e-9");
}

TEST(XmlFragment, PreserveListAndAppendOrder)
{
    USerStorageXML xml;
    ASSERT_TRUE(xml.Load("<Root><Value>1</Value></Root>", "Root"));
    ASSERT_TRUE(xml.LoadToNode("<Value>2</Value><Value>3</Value>", "", false));
    ASSERT_EQ(xml.GetNumNodes(), 3);
    for (int i=0; i<3; ++i)
        EXPECT_EQ(xml.ReadString("Value", i, ""), std::to_string(i+1));
}

TEST(XmlFragment, UninitializedSourceOrDestination)
{
    USerStorageXML model, empty;
    ASSERT_TRUE(model.Load("<Model><Cm>1e-9</Cm></Model>", "Model"));
    EXPECT_FALSE(empty.LoadToNode(model, true));
    EXPECT_FALSE(empty.LoadFieldsToNode(model, true));
    EXPECT_FALSE(model.LoadToNode(empty, true));
    EXPECT_FALSE(model.LoadFieldsToNode(empty, true));
    EXPECT_EQ(model.ReadString("Cm", ""), "1e-9");
}

TEST(XmlFragment, CopyFieldsPreservesSourceCursor)
{
    USerStorageXML source, target;
    ASSERT_TRUE(source.Load("<Model><TauM>0.01</TauM><Cm>1e-9</Cm></Model>", "Model"));
    ASSERT_TRUE(source.SelectNode("Cm"));
    EXPECT_EQ(source.GetNodeText(), "1e-9");
    ASSERT_TRUE(target.Load("<Target><Old/></Target>", "Target"));
    ASSERT_TRUE(target.LoadFieldsToNode(source, true));
    EXPECT_EQ(target.GetNumNodes(), 2);
    EXPECT_EQ(target.ReadString("TauM", ""), "0.01");
    EXPECT_EQ(source.GetNodeName(), "Cm");
    EXPECT_EQ(source.GetNodeText(), "1e-9");
}

TEST(XmlFragment, SelfCopyCapturesSourceBeforeReplacement)
{
    USerStorageXML xml;
    ASSERT_TRUE(xml.Load("<Model><Cm>1e-9</Cm></Model>", "Model"));
    ASSERT_TRUE(xml.LoadFieldsToNode(xml, true));
    EXPECT_EQ(xml.ReadString("Cm", ""), "1e-9");
    ASSERT_TRUE(xml.LoadToNode(xml, true));
    ASSERT_TRUE(xml.SelectNode("Model"));
    EXPECT_EQ(xml.ReadString("Cm", ""), "1e-9");
}

TEST(XmlFragment, IncompleteInputDoesNotReplaceChildren)
{
    USerStorageXML xml;
    ASSERT_TRUE(xml.Load("<Model><TauM>0.01</TauM></Model>", "Model"));
    for (const char* fragment : {"<New><Cm>1e-9</Cm>", "<New><Cm></New>", "<New id=\"1"}) {
        EXPECT_FALSE(xml.LoadToNode(fragment, "New", true));
        EXPECT_EQ(xml.ReadString("TauM", ""), "0.01");
    }
}

TEST(XmlFragment, AnonymousComponentListKeepsLibraryAttributes)
{
    USerStorageXML components, library;
    ASSERT_TRUE(components.Load("<TypeA/><TypeB/>", ""));
    ASSERT_TRUE(library.Load("<MockLib Name=\"Pulse\"><Old/></MockLib>", "MockLib"));
    ASSERT_TRUE(library.LoadToNode(components, true));
    ASSERT_EQ(library.GetNumNodes(), 2);
    EXPECT_EQ(library.GetNodeAttribute("Name"), "Pulse");
    EXPECT_EQ(components.GetNumNodes(), 2);
    ASSERT_TRUE(library.SelectNode("TypeB"));
}
