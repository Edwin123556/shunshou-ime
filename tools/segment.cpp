// 斷詞：unigram EM → bigram Viterbi。輸入一行一句，輸出以空白分隔的詞。
// 用法：segment words.txt out_dir iterations file...
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>
#include <unordered_map>
#include <algorithm>
#include <fstream>
#include <iostream>
using namespace std;
typedef vector<uint32_t> U32;
static void dec(const string&s,U32&o){o.clear();size_t i=0;while(i<s.size()){unsigned char c=s[i];uint32_t u;int n;if(c<0x80){u=c;n=1;}else if(c<0xE0){u=c&31;n=2;}else if(c<0xF0){u=c&15;n=3;}else{u=c&7;n=4;}for(int k=1;k<n&&i+k<s.size();k++)u=(u<<6)|(s[i+k]&63);o.push_back(u);i+=n;}}
static inline uint64_t hs(uint64_t x,uint32_t c){x^=c;x*=0x9E3779B97F4A7C15ull;x^=x>>32;return x;}
struct Trie{ // 雜湊字首樹
  unordered_map<uint64_t,int> m; // prefix hash → word id 或 -1（僅字首）
  void add(const U32&w,int id){uint64_t h=7;for(size_t i=0;i<w.size();i++){h=hs(h,w[i]);auto it=m.find(h);if(i+1==w.size())m[h]=id;else if(it==m.end())m[h]=-1;}}
};
vector<string> words;vector<double> uc;Trie T;int N0;
static bool han(uint32_t c){return (c>=0x3400&&c<=0x9fff);}
int idE,idN,idUnk;
int addw(const string&w,double f){U32 u;dec(w,u);int id=words.size();words.push_back(w);uc.push_back(f);T.add(u,id);return id;}
// 詞圖：每個起點 → (長度,詞id)
struct Edge{int len,id;};
static void lattice(const U32&u,vector<vector<Edge>>&L){
  int n=u.size();L.assign(n,{});
  for(int i=0;i<n;i++){
    if(u[i]=='<'&&i+2<n&&u[i+2]=='>'){L[i].push_back({3,u[i+1]=='E'?idE:idN});continue;}
    uint64_t h=7;for(int j=i;j<n&&j-i<10;j++){h=hs(h,u[j]);auto it=T.m.find(h);if(it==T.m.end())break;if(it->second>=0)L[i].push_back({j-i+1,it->second});}
    if(L[i].empty()||L[i][0].len!=1)L[i].insert(L[i].begin(),{1,idUnk});
  }
}
int main(int c,char**v){
  {ifstream f(v[1]);string l;while(getline(f,l)){auto t=l.find('\t');double fr=atof(l.c_str()+t+1);addw(l.substr(0,t),fr+0.3);}}
  for(const char*p:{"，","。","？","！","、","：","；","「","」","…","～"})addw(p,1000);
  idE=words.size();words.push_back("<E>");uc.push_back(1000);idN=words.size();words.push_back("<N>");uc.push_back(1000);idUnk=words.size();words.push_back("<unk>");uc.push_back(1);
  string out=v[2];int iters=atoi(v[3]);int W=words.size();
  fprintf(stderr,"vocab %d\n",W);
  vector<string> files(v+4,v+c);
  U32 u;vector<vector<Edge>> L;
  auto run_uni=[&](const vector<double>&cost,vector<double>&cnt,int stride){
    for(auto&fn:files){ifstream f(fn);string l;long ln=0;while(getline(f,l)){if((ln++)%stride)continue;dec(l,u);int n=u.size();if(!n)continue;lattice(u,L);vector<double> b(n+1,1e18);vector<int> bl(n+1),bi(n+1);b[0]=0;
      for(int i=0;i<n;i++){if(b[i]>1e17)continue;for(auto&e:L[i]){if(i+e.len>n)continue;double x=b[i]+cost[e.id];if(x<b[i+e.len]){b[i+e.len]=x;bl[i+e.len]=e.len;bi[i+e.len]=e.id;}}}
      for(int i=n;i>0;i-=bl[i])cnt[bi[i]]+=1;}}
  };
  vector<double> cost(W);
  auto setcost=[&](const vector<double>&ct,double add){double s=0;for(double x:ct)s+=x+add;for(int i=0;i<W;i++)cost[i]=-log((ct[i]+add)/s);cost[idUnk]=20;};
  setcost(uc,0.0);
  vector<double> cnt;
  for(int it=0;it<iters;it++){cnt.assign(W,0);run_uni(cost,cnt,it+1<iters?3:1);setcost(cnt,it==0?0.5:0.2);fprintf(stderr,"iter %d\n",it);}
  // bigram 統計
  vector<uint64_t> pairs;pairs.reserve(120000000);
  auto seg_uni=[&](const string&l,vector<int>&o){dec(l,u);int n=u.size();o.clear();if(!n)return;lattice(u,L);vector<double> b(n+1,1e18);vector<int> bl(n+1),bi(n+1);b[0]=0;for(int i=0;i<n;i++){if(b[i]>1e17)continue;for(auto&e:L[i]){if(i+e.len>n)continue;double x=b[i]+cost[e.id];if(x<b[i+e.len]){b[i+e.len]=x;bl[i+e.len]=e.len;bi[i+e.len]=e.id;}}}for(int i=n;i>0;i-=bl[i])o.push_back(bi[i]);reverse(o.begin(),o.end());};
  vector<int> o;const int BOS=W;
  for(auto&fn:files){ifstream f(fn);string l;while(getline(f,l)){seg_uni(l,o);int p=BOS;for(int x:o){pairs.push_back(((uint64_t)p<<32)|x);p=x;}}}
  fprintf(stderr,"tokens %zu\n",pairs.size());
  sort(pairs.begin(),pairs.end());
  vector<uint64_t> bk;vector<uint32_t> bv;vector<double> ctx(W+1);
  for(size_t i=0;i<pairs.size();){size_t j=i;while(j<pairs.size()&&pairs[j]==pairs[i])j++;ctx[pairs[i]>>32]+=j-i;if(j-i>=2){bk.push_back(pairs[i]);bv.push_back(j-i);}i=j;}
  vector<uint64_t>().swap(pairs);
  fprintf(stderr,"bigrams>=2 %zu\n",bk.size());
  // 建立 ctx → 範圍
  vector<uint32_t> st(W+2,0);{size_t k=0;for(int w=0;w<=W;w++){st[w]=k;while(k<bk.size()&&(int)(bk[k]>>32)==w)k++;}st[W+1]=bk.size();}
  vector<double> uni(W);for(int i=0;i<W;i++)uni[i]=exp(-cost[i]);
  auto bp=[&](int a,int b)->double{double lam=ctx[a]/(ctx[a]+20.0);double pb=0;if(st[a+1]>st[a]){uint64_t key=((uint64_t)a<<32)|b;auto it=lower_bound(bk.begin()+st[a],bk.begin()+st[a+1],key);if(it!=bk.begin()+st[a+1]&&*it==key)pb=bv[it-bk.begin()]/ctx[a];}return -log(lam*0.8*pb+(1-lam*0.8)*uni[b]);};
  // bigram Viterbi，輸出；同時重新計數
  cnt.assign(W,0);
  for(auto&fn:files){string base=fn.substr(fn.rfind('/')+1);ifstream f(fn);FILE*fo=fopen((out+"/"+base).c_str(),"w");string l;string ob;
    while(getline(f,l)){dec(l,u);int n=u.size();if(!n)continue;lattice(u,L);
      struct S{double c;int from,id,prev;};static vector<vector<S>> b;b.assign(n+1,{});b[0].push_back({0,-1,BOS,-1});
      for(int i=0;i<n;i++){if(b[i].empty())continue;
        if(b[i].size()>6){nth_element(b[i].begin(),b[i].begin()+6,b[i].end(),[](const S&x,const S&y){return x.c<y.c;});b[i].resize(6);}
        for(auto&e:L[i]){int j=i+e.len;if(j>n)continue;double best=1e18;int bpv=-1;for(size_t k=0;k<b[i].size();k++){double x=b[i][k].c+bp(b[i][k].id,e.id);if(x<best){best=x;bpv=k;}}
          b[j].push_back({best,i,e.id,bpv});}}
      if(b[n].empty())continue;
      size_t bi=0;for(size_t k=1;k<b[n].size();k++)if(b[n][k].c<b[n][bi].c)bi=k;
      o.clear();int i=n;int k=bi;while(i>0){S s=b[i][k];o.push_back(s.id);k=s.prev;i=s.from;}
      reverse(o.begin(),o.end());ob.clear();for(int x:o){cnt[x]++;ob+=(x==idUnk)?"<unk>":words[x];ob+=' ';}ob.back()='\n';fputs(ob.c_str(),fo);}
    fclose(fo);fprintf(stderr,"%s done\n",base.c_str());}
  FILE*fc=fopen((out+"/_counts.tsv").c_str(),"w");for(int i=0;i<W;i++)fprintf(fc,"%s\t%.0f\n",words[i].c_str(),cnt[i]);fclose(fc);
}
