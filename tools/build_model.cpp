// lexicon.tsv + ARPA → model.dat（引擎直接記憶體映射）
// 用法：build_model lexicon.tsv words.txt lm.arpa model.dat [vocab_min_keep]
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <cmath>
#include <string>
#include <vector>
#include <unordered_map>
#include <map>
#include <algorithm>
#include <fstream>
#include <iostream>
#include "../engine/model_format.h"
using namespace std;
static u16string u16(const string&s){u16string o;size_t i=0;while(i<s.size()){unsigned char c=s[i];uint32_t u;int n;if(c<0x80){u=c;n=1;}else if(c<0xE0){u=c&31;n=2;}else if(c<0xF0){u=c&15;n=3;}else{u=c&7;n=4;}for(int k=1;k<n&&i+k<s.size();k++)u=(u<<6)|(s[i+k]&63);if(u<0x10000)o.push_back(u);else{u-=0x10000;o.push_back(0xD800+(u>>10));o.push_back(0xDC00+(u&1023));}i+=n;}return o;}
int main(int c,char**v){
  const double L10=log(10.0);
  // 1. ARPA
  ifstream f(v[3]);string l;unordered_map<string,int> id;vector<string> ws;vector<float> up,ub;
  auto split=[&](const string&s,vector<string>&o){o.clear();size_t i=0;while(i<s.size()){while(i<s.size()&&(s[i]==' '||s[i]=='\t'))i++;size_t j=i;while(j<s.size()&&s[j]!=' '&&s[j]!='\t')j++;if(j>i)o.push_back(s.substr(i,j-i));i=j;}};
  vector<string> a;int sec=0;
  struct Bi{uint32_t a,b;float p,bo;};struct Tri{uint32_t a,b,c;float p;};vector<Bi> B;vector<Tri> R;
  double unkp=-15.9;
  auto newid=[&](const string&w){auto it=id.find(w);if(it!=id.end())return it->second;int k=ws.size();id[w]=k;ws.push_back(w);up.push_back(0);ub.push_back(0);return k;};
  newid("<unk>");newid("<s>");newid("</s>");newid("<E>");newid("<N>");
  while(getline(f,l)){if(l.empty())continue;if(l[0]=='\\'){if(l=="\\1-grams:")sec=1;else if(l=="\\2-grams:")sec=2;else if(l=="\\3-grams:")sec=3;else sec=0;continue;}if(!sec)continue;split(l,a);
    if(sec==1){int k=newid(a[1]);up[k]=atof(a[0].c_str())*L10;ub[k]=a.size()>2?atof(a[2].c_str())*L10:0;if(a[1]=="<unk>")unkp=up[k];}
    else if(sec==2){B.push_back({(uint32_t)id[a[1]],(uint32_t)id[a[2]],(float)(atof(a[0].c_str())*L10),a.size()>3?(float)(atof(a[3].c_str())*L10):0});}
    else R.push_back({(uint32_t)id[a[1]],(uint32_t)id[a[2]],(uint32_t)id[a[3]],(float)(atof(a[0].c_str())*L10)});}
  fprintf(stderr,"arpa: %zu uni %zu bi %zu tri\n",ws.size(),B.size(),R.size());
  int seen=ws.size();
  // 2. 詞庫（未在語料出現者給低機率）
  unordered_map<string,double> fr;{ifstream g(v[2]);while(getline(g,l)){auto t=l.find('\t');fr[l.substr(0,t)]=atof(l.c_str()+t+1);}}
  struct Lx{int w;vector<uint16_t> s;float cost;};vector<Lx> X;map<int,int> syl;
  {ifstream g(v[1]);while(getline(g,l)){size_t t1=l.find('\t'),t2=l.rfind('\t');string w=l.substr(0,t1);split(l.substr(t1+1,t2-t1-1),a);Lx x;bool isnew=!id.count(w);x.w=newid(w);if(isnew){double q=fr.count(w)?fr[w]:0;up[x.w]=unkp-2.5+min(3.0,0.35*log(1+q));ub[x.w]=0;}for(auto&q:a){int cd=atoi(q.c_str());syl[cd]=0;x.s.push_back(cd);}x.cost=-atof(l.c_str()+t2+1);X.push_back(x);}}
  up[1]=-99;
  // 3. 依機率重新編號（特殊詞固定 0..4）
  int W=ws.size();vector<int> ord(W);for(int i=0;i<W;i++)ord[i]=i;stable_sort(ord.begin()+5,ord.end(),[&](int p,int q){return up[p]>up[q];});vector<uint32_t> ren(W);for(int i=0;i<W;i++)ren[ord[i]]=i;
  if(W>=(1<<18)){fprintf(stderr,"vocab too big %d\n",W);return 1;}
  int ns=0;vector<uint16_t> scode;for(auto&p:syl){p.second=ns++;scode.push_back(p.first);}
  fprintf(stderr,"vocab %d (seen %d) syl %d\n",W,seen,ns);
  // 4. 字首樹（BFS 編號，子節點連續）
  struct Nd{map<int,int> ch;vector<pair<uint32_t,float>> en;};vector<Nd> T(1);
  for(auto&x:X){int n=0;for(uint16_t s:x.s){int k=syl[s];auto it=T[n].ch.find(k);if(it==T[n].ch.end()){T[n].ch[k]=T.size();n=T.size();T.emplace_back();}else n=it->second;}T[n].en.push_back({ren[x.w],x.cost});}
  vector<int> bfs{0};vector<uint16_t> nsyl{0xFFFF};for(size_t i=0;i<bfs.size();i++)for(auto&p:T[bfs[i]].ch){bfs.push_back(p.second);nsyl.push_back(p.first);}
  vector<uint32_t> nch,nen,ent;uint32_t cur=1;for(size_t i=0;i<bfs.size();i++){nch.push_back(cur);cur+=T[bfs[i]].ch.size();nen.push_back(ent.size());auto&E=T[bfs[i]].en;sort(E.begin(),E.end(),[&](auto&p,auto&q){return up[ord[p.first]]-p.second>up[ord[q.first]]-q.second;});uint32_t last=~0u;for(auto&e:E){if(e.first==last)continue;last=e.first;int q=min(4095,(int)lround(e.second*256));ent.push_back(e.first|(q<<20));}}
  nch.push_back(cur);nen.push_back(ent.size());
  // 5. n-gram 量化
  for(auto&b:B){b.a=ren[b.a];b.b=ren[b.b];}for(auto&t:R){t.a=ren[t.a];t.b=ren[t.b];t.c=ren[t.c];}
  sort(B.begin(),B.end(),[](const Bi&x,const Bi&y){return x.a!=y.a?x.a<y.a:x.b<y.b;});
  sort(R.begin(),R.end(),[](const Tri&x,const Tri&y){return x.a!=y.a?x.a<y.a:x.b!=y.b?x.b<y.b:x.c<y.c;});
  auto qp=[](float p)->uint32_t{int q=lround(-p*LM_PSCALE);return q<0?0:q>16383?16383:q;};
  auto qb=[](float b)->uint16_t{int q=lround((b+12.0f)*4096);return q<0?0:q>65535?65535:q;};
  vector<uint32_t> bst(W+1),bk(B.size()),tst(B.size()+1),tk;vector<uint16_t> bb(B.size());tk.reserve(R.size());
  {size_t k=0;for(int w=0;w<W;w++){bst[w]=k;while(k<B.size()&&(int)B[k].a==w)k++;}bst[W]=B.size();}
  {size_t k=0;size_t lost=0;for(size_t i=0;i<B.size();i++){bk[i]=(B[i].b<<14)|qp(B[i].p);bb[i]=qb(B[i].bo);tst[i]=tk.size();while(k<R.size()&&(R[k].a<B[i].a||(R[k].a==B[i].a&&R[k].b<B[i].b))){k++;lost++;}while(k<R.size()&&R[k].a==B[i].a&&R[k].b==B[i].b){tk.push_back((R[k].c<<14)|qp(R[k].p));k++;}}tst[B.size()]=tk.size();fprintf(stderr,"tri kept %zu lost %zu\n",tk.size(),lost);}
  // 6. 字串池
  vector<uint32_t> wo;vector<uint16_t> pool;vector<float> P(W),Bw(W);for(int i=0;i<W;i++){wo.push_back(pool.size());for(char16_t ch:u16(ws[ord[i]]))pool.push_back(ch);P[i]=up[ord[i]];Bw[i]=ub[ord[i]];}wo.push_back(pool.size());
  ModelHeader H;memset(&H,0,sizeof H);memcpy(H.magic,MODEL_MAGIC,8);H.nWords=W;H.nSeen=seen;H.nBi=bk.size();H.nTri=tk.size();H.nSyl=ns;H.nNodes=nsyl.size();H.nEntries=ent.size();H.nPool=pool.size();
  FILE*o=fopen(v[4],"wb");fwrite(&H,sizeof H,1,o);
  auto sec_=[&](int k,const void*p,size_t n){long pos=ftell(o);while(pos%8){fputc(0,o);pos++;}H.off[k]=pos;H.len[k]=n;fwrite(p,1,n,o);};
#define S(k,x) sec_(k,x.data(),x.size()*sizeof(x[0]))
  S(SEC_WOFF,wo);S(SEC_POOL,pool);S(SEC_UPROB,P);S(SEC_UBOW,Bw);S(SEC_BSTART,bst);S(SEC_BKEY,bk);S(SEC_BBOW,bb);S(SEC_TSTART,tst);S(SEC_TKEY,tk);S(SEC_SYL,scode);S(SEC_NSYL,nsyl);S(SEC_NCHILD,nch);S(SEC_NENTRY,nen);S(SEC_ENTRY,ent);
  H.fileSize=ftell(o);fseek(o,0,SEEK_SET);fwrite(&H,sizeof H,1,o);fclose(o);fprintf(stderr,"nodes %zu entries %zu size %.1f MB\n",nsyl.size(),ent.size(),H.fileSize/1e6);
}
