#include <gtest/gtest.h>
#include <vector>
#include <cmath>
#include <limits>

#include "rdk.h"
#include "../../../../Core/Engine/UEngine.h"
#include "../Core/Math/MDMatrix.h"
#include "../Core/Math/MDVector.h"
#include "../Core/Math/MMatrix.h"
#include "../Core/Serialize/USerStorageXML.h"

using namespace RDK;

TEST(EnvironmentId, EmptyPathCanBeComparedWithClearedStorage)
{
    const UIdVector empty;
    UIdVector path(17);
    EXPECT_NE(path, empty);
    EXPECT_TRUE(empty < path);
    path.Clear();
    EXPECT_EQ(path, empty);
    EXPECT_EQ(empty, path);
    EXPECT_FALSE(path < empty);
    EXPECT_FALSE(empty < path);
}

TEST(XmlTextEncoding, CopyConstructedChildrenAndMovedSubtreesAreReadable)
{
    XMLNode empty;
    XMLNode copy(empty);
    EXPECT_TRUE(copy.isEmpty());
    XMLNode root = XMLNode::createXMLTopNode(_CXML("Root"));
    XMLNode child = root.addChild(_CXML("Child"));
    child.addChild(_CXML("Grandchild"));
    XMLNode cloned = root.deepCopy();
    XMLNode other = XMLNode::createXMLTopNode(_CXML("Other"));
    other.addChild(child);
    EXPECT_EQ(root.nChildNode(), 0);
    EXPECT_EQ(other.nChildNode(), 1);
    EXPECT_STREQ(other.getChildNode(0).getChildNode(0).getName(), _CXML("Grandchild"));
    EXPECT_STREQ(cloned.getChildNode(0).getChildNode(0).getName(), _CXML("Grandchild"));
}

TEST(MatrixStorage, EmptyCopyDoesNotRequireBackingStorage)
{
    const MDMatrix<double> empty;
    MDMatrix<double> clone(empty);
    EXPECT_EQ(clone.GetSize(), 0);
    clone = static_cast<const double*>(nullptr);
    clone = static_cast<const void*>(nullptr);
    clone.Assign(1, 2, 1.);
    clone = empty;
    EXPECT_EQ(clone.GetSize(), 0);
    clone.Assign(1, 2, 0.);
    const double values[] = {2., 3.};
    clone = values;
    EXPECT_DOUBLE_EQ(clone(0, 1), 3.);
}

TEST(XmlTextEncoding, Utf8BomAndDeclarationPreserveNumericTagsAndText)
{
    const std::string body="<Project><Channels><00><Value>4000</Value></00></Channels><Text>&lt;x&gt; &amp; text</Text></Project>";
    for(const std::string& prefix:std::vector<std::string>{"","\xef\xbb\xbf","<?xml version=\"1.0\" encoding=\"UTF-8\"?>","\xef\xbb\xbf<?xml version=\"1.0\" encoding=\"UTF-8\"?>"})
    {
        SCOPED_TRACE(prefix);
        USerStorageXML storage;ASSERT_TRUE(storage.Load(prefix+body,"Project"));
        ASSERT_TRUE(storage.SelectNode("Channels"));ASSERT_TRUE(storage.SelectNode("00"));
        ASSERT_TRUE(storage.SelectNode("Value"));EXPECT_EQ(storage.GetNodeText(),"4000");
        storage.SelectRoot();ASSERT_TRUE(storage.SelectNode("Text"));EXPECT_EQ(storage.GetNodeText(),"<x> & text");
    }
}

TEST(XmlTextEncoding, BomDoesNotManufactureMissingRootOrContent)
{
    USerStorageXML storage;
    EXPECT_FALSE(storage.Load("\xef\xbb\xbf","Project"));
    EXPECT_FALSE(storage.Load("\xef\xbb\xbf<Other/>","Project"));
    ASSERT_TRUE(storage.Load("<Project><Text>old</Text></Project>","Project"));
    EXPECT_FALSE(storage.Load("\xef\xbb\xbf","Project"));
}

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

namespace {
template<class T> void ExpectExactFloatingMatrixRoundtrip()
{
    MDMatrix<T> before(2,3);
    before(0,0)=std::nextafter(T(1),T(2));
    before(0,1)=std::nextafter(T(1e-9),T(2e-9));
    before(0,2)=T(-.01234567890123456789L);
    before(1,0)=std::numeric_limits<T>::min();
    before(1,1)=std::numeric_limits<T>::max();
    before(1,2)=T(.001234567890123456789L);
    USerStorageXML source;ASSERT_TRUE(source.Create("Matrix"));source << before;
    std::string text;ASSERT_TRUE(source.Save(text));
    USerStorageXML loaded;ASSERT_TRUE(loaded.Load(text,"Matrix"));
    MDMatrix<T> after;loaded >> after;
    ASSERT_EQ(after.GetRows(),2);ASSERT_EQ(after.GetCols(),3);
    for(int r=0;r<2;++r)for(int c=0;c<3;++c)
    {
        SCOPED_TRACE(std::to_string(r)+","+std::to_string(c));
        EXPECT_EQ(after(r,c),before(r,c));
    }
}
}

TEST(MatrixNodeTextFormat, MDMatrixFloatRoundtripPreservesAllSignificantDigits)
{ ExpectExactFloatingMatrixRoundtrip<float>(); }
TEST(MatrixNodeTextFormat, MDMatrixDoubleRoundtripPreservesAllSignificantDigits)
{ ExpectExactFloatingMatrixRoundtrip<double>(); }
TEST(MatrixNodeTextFormat, MDMatrixLongDoubleRoundtripPreservesAllSignificantDigits)
{ ExpectExactFloatingMatrixRoundtrip<long double>(); }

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

namespace {
class NumericXmlCell : public UNet {
public:
    int changes=0;
    template<class T> bool countChange(const T&) { ++changes; return true; }
    template<class T> using Field=UProperty<T,NumericXmlCell,ptPubParameter>;
    Field<double> Scalar{"Scalar",this,&NumericXmlCell::countChange<double>};
    Field<std::vector<int>> Sites{"Sites",this,&NumericXmlCell::countChange<std::vector<int>>};
    Field<std::vector<double>> Weights{"Weights",this,&NumericXmlCell::countChange<std::vector<double>>};
    Field<std::vector<float>> Nested{"Nested",this,&NumericXmlCell::countChange<std::vector<float>>};
    Field<MDMatrix<double>> Matrix{"Matrix",this,&NumericXmlCell::countChange<MDMatrix<double>>};
};

class NumericXmlEngine : public UEngine {
    NumericXmlCell& cell;
public:
    explicit NumericXmlEngine(NumericXmlCell& c) : cell(c) {}
    UEPtr<UContainer> FindComponent(const char*) const override { return &cell; }
};

template<class Field>
void CheckRejectedProperty(NumericXmlCell& cell, Field& field, const std::string& bad)
{
    const auto name=field.GetName();
    std::string before,after;
    cell.GetPropertyValue(name,before);
    ASSERT_FALSE(before.empty());
    for(bool simple:{false,true}) {
        USerStorageXML xml;
        if(!simple) xml.Create("Owner");
        ASSERT_TRUE(field.Save(&xml,simple));
        if(simple) xml.SelectRoot();
        else ASSERT_TRUE(xml.SelectNode(name));
        const auto valid=xml.GetNodeText();
        xml.SetNodeText(bad);
        if(!simple) xml.SelectUp();
        const int changes=cell.changes;
        EXPECT_FALSE(field.Load(&xml,simple));
        EXPECT_EQ(changes,cell.changes);
        cell.GetPropertyValue(name,after);
        EXPECT_EQ(before,after);
        if(simple) xml.SelectRoot();
        else {
            ASSERT_EQ("Owner",xml.GetNodeName());
            ASSERT_TRUE(xml.SelectNode(name));
        }
        xml.SetNodeText(valid);
        if(!simple) xml.SelectUp();
        ASSERT_TRUE(field.Load(&xml,simple));
        cell.GetPropertyValue(name,after);
        EXPECT_EQ(before,after);
    }
}
}

TEST(NumericXml, PropertyRejectsInvalidTextBeforeCallingSetter)
{
    NumericXmlCell cell;
    cell.Scalar=1.e-9;
    cell.Sites=std::vector<int>{1,-2};
    cell.Weights=std::vector<double>{.01,.2};
    MDMatrix<double> m(2,2);
    m(0,0)=1.e-9; m(0,1)=.01; m(1,0)=-.07; m(1,1)=1.;
    cell.Matrix=m;
    ASSERT_GT(cell.changes,0);
    CheckRejectedProperty(cell,cell.Scalar,"1e9999");
    CheckRejectedProperty(cell,cell.Sites,"3 2147483648");
    CheckRejectedProperty(cell,cell.Weights,"0.3 1x");
    CheckRejectedProperty(cell,cell.Matrix,"8 9\n10 error");
    NumericXmlEngine editor(cell);
    EXPECT_EQ(RDK_E_MODEL_PROPERTY_NOT_FOUND,editor.Model_SetComponentPropertyValue("","Missing","0"));
    EXPECT_EQ(RDK_E_MODEL_LOAD_COMPONENT_PROPERTIES_FAIL,
              editor.Model_SetComponentPropertyValue("","Matrix","8 9\n10 error"));
    EXPECT_EQ(RDK_E_MODEL_LOAD_COMPONENT_PROPERTIES_FAIL,
              editor.Model_SetComponentPropertyValue("","Scalar","0.1x"));
    EXPECT_EQ(1.e-9,cell.Scalar.GetData());
    EXPECT_EQ(RDK_SUCCESS,editor.Model_SetComponentPropertyValue("","Scalar","0,01"));
    EXPECT_EQ(.01,cell.Scalar.GetData());
    cell.SetPropertyValue("Matrix","8 9\n10 error");
    ASSERT_EQ(2,cell.Matrix->GetRows());
    ASSERT_EQ(2,cell.Matrix->GetCols());
    EXPECT_EQ(1.e-9,(*cell.Matrix)(0,0));
    cell.SetPropertyValue("Matrix","8 9\n10 1,25");
    EXPECT_EQ(1.25,(*cell.Matrix)(1,1));
}

TEST(NumericXml, InvalidNestedVectorRestoresCursorAndCanRetry)
{
    NumericXmlCell cell;
    cell.Nested=std::vector<float>{1.f,2.f};
    USerStorageXML xml;
    xml.Create("Owner");
    ASSERT_TRUE(cell.Nested.Save(&xml,false));
    ASSERT_TRUE(xml.SelectNode("Nested"));
    ASSERT_TRUE(xml.SelectNode("elem",1));
    xml.SetNodeText("bad");
    xml.SelectUp();
    xml.SelectUp();
    int changes=cell.changes;
    EXPECT_FALSE(cell.Nested.Load(&xml,false));
    EXPECT_EQ("Owner",xml.GetNodeName());
    EXPECT_EQ(changes,cell.changes);
    EXPECT_EQ((std::vector<float>{1.f,2.f}),cell.Nested.GetData());
    ASSERT_TRUE(xml.SelectNode("Nested"));
    ASSERT_TRUE(xml.SelectNode("elem",1));
    xml.SetNodeText("3.5");
    xml.SelectUp();
    xml.SelectUp();
    EXPECT_TRUE(cell.Nested.Load(&xml,false));
    EXPECT_EQ((std::vector<float>{1.f,3.5f}),cell.Nested.GetData());
    EXPECT_GT(cell.changes,changes);
}

TEST(NumericXml, CheckedMatrixAndVectorReadersPreserveDestination)
{
    USerStorageXML xml;
    xml.Create("Value");
    xml.SetNodeAttribute("Size","2");
    xml.SetNodeText("7 bad");
    MVector<double,2> v;
    MMatrix<double,1,2> m;
    MDVector<double> d;
    d.Resize(2);
    v.Data[0][0]=m.Data[0][0]=d.Data[0]=1.;
    v.Data[1][0]=m.Data[0][1]=d.Data[1]=2.;
    EXPECT_FALSE(ReadPropertyXml(xml,v));
    EXPECT_FALSE(ReadPropertyXml(xml,m));
    EXPECT_FALSE(ReadPropertyXml(xml,d));
    ASSERT_EQ(2,d.GetRows());
    for(int i=0;i<2;++i) {
        EXPECT_EQ(i+1,v.Data[i][0]);
        EXPECT_EQ(i+1,m.Data[0][i]);
        EXPECT_EQ(i+1,d.Data[i]);
    }
    xml.SetNodeText("7 1,25");
    ASSERT_TRUE(ReadPropertyXml(xml,v));
    ASSERT_TRUE(ReadPropertyXml(xml,m));
    ASSERT_TRUE(ReadPropertyXml(xml,d));
    EXPECT_EQ(1.25,v.Data[1][0]);
    EXPECT_EQ(1.25,m.Data[0][1]);
    EXPECT_EQ(1.25,d.Data[1]);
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
