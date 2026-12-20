#include "../runtime/cs_runtime.h"
#include <cassert>
#include <iostream>
using namespace cs;
#define CHECK(x) do{ if(!(x)){ std::cerr<<"FAIL line "<<__LINE__<<": "#x"\n"; return 1; } }while(0)
int main(){
    CHECK(ToStr(1.5f).str()=="1.5"); CHECK(ToStr(0.1f).str()=="0.1"); CHECK(ToStr(100.0).str()=="100");
    CHECK(ToStr(1e20).str()=="1E+20"); CHECK(ToStr(-0.25).str()=="-0.25"); CHECK(ToStr(0.00001).str()=="1E-05");
    CHECK(ToStr(3.14159f).str()=="3.14159"); CHECK(ToStr(123456789.0).str()=="123456789");
    CHECK(Fmt(5,String("D3")).str()=="005"); CHECK(Fmt(3.14159,String("F2")).str()=="3.14");
    CHECK(Fmt(1234567,String("N0")).str()=="1,234,567"); CHECK(Fmt(255,String("X2")).str()=="FF");
    CHECK(Fmt(2.5,String("0.00")).str()=="2.50"); CHECK(Fmt(7,String("00")).str()=="07");
    CHECK(Align(String("ab"),5).str()=="   ab"); CHECK(Align(String("ab"),-5).str()=="ab   ");
    CHECK(StrSwitch(String("b"),{"a","b"})==1); CHECK(StrSwitch(String("z"),{"a","b"})==-1);
    Dictionary<String,int>* d=new Dictionary<String,int>();
    d->Add(String("z"),1); d->Add(String("a"),2); d->Add(String("m"),3);
    std::string order; for(KeyValuePair<String,int> kv : *d) order+=kv.Key().str();
    CHECK(order=="zam"); d->Remove(String("a")); d->Add(String("b"),4);
    order=""; for(auto kv : *d) order+=kv.Key().str(); CHECK(order=="zmb");
    (*d)[String("q")]=9; CHECK(d->Count()==4); int o; CHECK(d->TryGetValue(String("q"),o)&&o==9);
    CHECK(d->Values()->Count()==4);
    LinkedList<int>* l=new LinkedList<int>(); l->AddLast(1); l->AddLast(2); l->AddFirst(0);
    int sum=0; for(int x:*l) sum=sum*10+x; CHECK(sum==12); l->Remove(l->First()); CHECK(l->Count()==2&&l->First()->Value()==1);
    Queue<int> q; q.Enqueue(1); q.Enqueue(2); CHECK(q.Dequeue()==1&&q.Count()==1);
    Stack<int> st; st.Push(1); st.Push(2); int f=0; for(int x:st){f=x;break;} CHECK(f==2);
    List<int>* li=new List<int>(); li->Add(3); li->Add(1); li->Add(2); li->Sort(); CHECK((*li)[0]==1);
    li->Sort([](int a,int b){return b-a;}); CHECK((*li)[0]==3);
    auto e=li->GetEnumerator(); int c=0; while(e.MoveNext()) c+=e.Current(); CHECK(c==6);
    int pv; CHECK(Int32::TryParse(String("42"),pv)&&pv==42); CHECK(!Int32::TryParse(String("x"),pv));
    std::cout<<"v05 shapes OK\n"; return 0;
}
