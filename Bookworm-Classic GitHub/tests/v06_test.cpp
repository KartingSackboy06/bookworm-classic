#include "../runtime/cs_runtime.h"
#include <iostream>
using namespace cs;
#define CHECK(x) do{ if(!(x)){ std::cerr<<"FAIL line "<<__LINE__<<": "#x"\n"; return 1; } }while(0)
int main(){
    CHECK(Str::Substring(String("hello"),1,3).str()=="ell"); CHECK(Str::Substring(String("hello"),2).str()=="llo");
    CHECK(Str::IndexOf(String("hello"),String("ll"))==2); CHECK(Str::IndexOf(String("hello"),(char16_t)'z')==-1);
    CHECK(Str::ToUpper(String("aB")).str()=="AB"); CHECK(Str::Trim(String("  x ")).str()=="x");
    CHECK(Str::Replace(String("a,b"),(char16_t)',',(char16_t)';').str()=="a;b");
    CHECK(Str::Replace(String("aXXb"),String("XX"),String("-")).str()=="a-b");
    Array<String>* sp=Str::Split(String("a,b c"),MakeArray<char16_t>({u',',u' '})); CHECK(sp->Length()==3&&(*sp)[2].str()=="c");
    CHECK(Str::Equals(String("A"),String("a"),StringComparison::OrdinalIgnoreCase));
    CHECK(Str::Concat(String("a"),1,String("b")).str()=="a1b");
    CHECK(FormatStr(String("x{0}-{1:D3}-{0,4}"),5,7).str()=="x5-007-   5");
    CHECK(Str::Format(String("{0}!"),3).str()=="3!");
    CHECK(FormatStr(String("{{{0}}}"),String("q")).str()=="{q}");
    StringBuilder* sb=new StringBuilder(); sb->Append(String("a"))->Append(1)->Append((char16_t)'c')->Append(2.5f); CHECK(sb->ToString().str()=="a1c2.5");
    sb->Replace(String("1"),String("!")); CHECK(sb->ToString().str()=="a!c2.5"); CHECK(sb->Length()==6); sb->set_Length(2); CHECK(sb->ToString().str()=="a!");
    Array<uint8_t>* b=BitConverter::GetBytes((int32_t)258); CHECK((*b)[0]==2&&(*b)[1]==1&&BitConverter::ToInt32(b,0)==258);
    CHECK(Convert::ToInt32(String("ff"),16)==255); CHECK(Convert::ToInt32(2.5)==2); CHECK(Convert::ToSingle(String("1.5"))==1.5f);
    List<int>* l=new List<int>(); l->Add(1); l->Add(2); l->Add(3);
    CHECK(Enumerable::Count(l)==3&&Enumerable::Last(l)==3&&Enumerable::First(l)==1&&l->size()==3&&l->back()==3);
    l->Resize(5); CHECK(l->Count()==5&&(*l)[4]==0); l->Reserve(2); CHECK(l->Count()==2);
    Array<int>* ar=l->ToArray(); CHECK(ar->Length()==2);
    Dictionary<String,int>* d=new Dictionary<String,int>(StringComparer::OrdinalIgnoreCase());
    d->Add(String("Abc"),1); int o; CHECK(d->TryGetValue(String("aBC"),o)&&o==1); CHECK(d->ContainsKey(String("ABC")));
    auto en=d->GetEnumerator(); CHECK(en.MoveNext()&&en.Current().Key().str()=="Abc"&&!en.MoveNext());
    CHECK(Int32::MaxValue==2147483647&&Single::Epsilon>0&&UInt32::MaxValue==4294967295u);
    CHECK(!OperatingSystem::IsAndroid()); CHECK(EventArgs::Empty!=nullptr);
    Random* r=new Random(5); for(int i=0;i<100;i++){int v=r->Next(10); CHECK(v>=0&&v<10);}
    int* np=CreateInstance<int*>(); CHECK(np!=nullptr); CHECK(CreateInstance<int>()==0);
    struct Cmp : Comparer<int> { int Compare(int a,int b) override { return b-a; } };
    List<int>* sl=new List<int>(); sl->Add(1); sl->Add(3); sl->Add(2); sl->Sort(new Cmp()); CHECK((*sl)[0]==3&&sl->Last()==1&&sl->First()==3);
    LinkedList<int>* ll=new LinkedList<int>(); ll->AddLast(4); ll->AddLast(5); auto le=ll->GetEnumerator(); int ls=0; while(le.MoveNext()) ls+=le.Current(); CHECK(ls==9);
    Queue<int> qq; qq.Enqueue(7); qq.Enqueue(8); auto qe=qq.GetEnumerator(); CHECK(qe.MoveNext()&&qe.Current()==7);
    Stack<int> ss; ss.Push(1); ss.Push(2); auto se=ss.GetEnumerator(); CHECK(se.MoveNext()&&se.Current()==2);
    Array<Object*>* oa=new Array<Object*>(3); (*oa)[0]=new Boxed<String>(String("a")); (*oa)[1]=new Boxed<int>(5); (*oa)[2]=new Boxed<float>(1.5f);
    CHECK(Str::Concat(oa).str()=="a51.5"); CHECK(Str::Format(String("{0}-{1}"),oa).str()=="a-5");
    CHECK(Convert::ToSingle((Object*)new Boxed<String>(String("2.5")))==2.5f);
    CHECK(DateTime::Now().Ticks()>0&&(DateTime::Now()-DateTime::Now()).TotalMilliseconds()<1000);
    std::cout<<"v06 OK\n"; return 0;
}
