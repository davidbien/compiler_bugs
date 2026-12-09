// cl /nologo /EHsc /O2 minimal.cpp && minimal.exe
// [stmt.dcl]/4: a static whose initialisation throws is initialised again on the next call. MSVC: the next call hangs.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <future>
#include <thread>

static int s_nBuilt = 0;
struct Member { Member() { if ( ++s_nBuilt == 1 ) throw 1; } }; // throws the first time only
struct Agg { Member m; };                                        // an aggregate
Agg & F() { static Agg s{}; return s; }                          // `static Agg s = Agg{};` is initialised again

int main()
{
  try { F(); } catch ( int ) { std::puts( "first call: threw" ); }
  std::future< void > done = std::async( std::launch::async, [] { F(); } );
  if ( done.wait_for( std::chrono::seconds( 2 ) ) != std::future_status::ready )
    std::puts( "second call: HUNG" ), std::fflush( stdout ), std::_Exit( 1 );
  std::puts( s_nBuilt == 2 ? "second call: retried" : "second call: returned, the static NOT initialised" );
  return s_nBuilt == 2 ? 0 : 1;
}
