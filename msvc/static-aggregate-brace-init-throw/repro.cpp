// A function-local static whose initialisation throws must be initialised again the next time control passes through
//  its declaration ( [stmt.dcl]/4 ). MSVC does not, where the static is of an aggregate type and is initialised by
//  aggregate initialisation - { }, { values }, = { ... }, ( values ), an array's { }. Each form below is a function
//  holding a static of that form; the first call's initialisation throws, the second call is made on a thread of its
//  own and watched. A form whose second call has not returned after two seconds is reported HUNG; one whose second
//  call returned without initialising the static ( no allocation, no constructor run ) is reported SKIPPED - what
//  /Zc:threadSafeInit- does with the same forms.
//
// Two ways to make the initialisation throw:
//  - "alloc": a member which allocates ( std::map, std::string ... ), and operator new throwing std::bad_alloc once;
//  - "ctor": a member whose default constructor throws once ( no allocation at all ).
//
// Exit status: 0 where every form was initialised again, 1 where any form hung or was skipped.

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <new>
#include <set>
#include <string>
#include <string_view>
#include <thread>

// ---- the throwing operator new: the n-th allocation from now throws ( 0: none ) ----
static std::atomic< int > g_nNewThrowsAt{ 0 };
static std::atomic< int > g_nNew{ 0 }; // allocations made: the second call initialised the static if it made any
void * operator new( std::size_t _n )
{
  if ( g_nNewThrowsAt.load() > 0 && g_nNewThrowsAt.fetch_sub( 1 ) == 1 )
    throw std::bad_alloc();
  ++g_nNew;
  void * pv = std::malloc( _n ? _n : 1 );
  if ( !pv )
    throw std::bad_alloc();
  return pv;
}
void operator delete( void * _pv ) noexcept { std::free( _pv ); }
void operator delete( void * _pv, std::size_t ) noexcept { std::free( _pv ); }

// ---- a member whose default constructor throws while g_fCtorThrows is set ----
static std::atomic< bool > g_fCtorThrows{ false };
static std::atomic< int > g_nThrowers{ 0 }; // constructors run: the second call initialised the static if it ran any
struct Thrower
{
  int m_n = 0;
  Thrower()
  {
    ++g_nThrowers;
    if ( g_fCtorThrows.exchange( false ) )
      throw 1;
  }
};

// ---- the types ----
struct AggMap { std::map< int, int > m_map; };                          // an aggregate with one allocating member
struct AggTwoMaps { std::map< int, int > m_a; std::map< int, int > m_b; }; // and with two
struct CtorMap { std::map< int, int > m_map; CtorMap() {} };              // the same with a constructor: not an aggregate
struct AggThrower { Thrower m_t; };                                       // an aggregate whose member's constructor throws
struct AggIntThrower { int m_n; Thrower m_t; };                           // and with a scalar member before it
struct CtorThrower { Thrower m_t; CtorThrower() {} };                     // the same with a constructor

// ---- the forms: each a function with a static of its own ----
AggMap & FAggMapBrace() { static AggMap s{}; return s; }
const AggMap & FConstAggMapBrace() { static const AggMap s{}; return s; }
AggTwoMaps & FAggTwoMapsBrace() { static AggTwoMaps s{}; return s; }
AggMap & FAggMapCopyBrace() { static AggMap s = AggMap{}; return s; }
AggMap & FAggMapCopyParen() { static AggMap s = AggMap(); return s; }
AggMap & FAggMapDefault() { static AggMap s; return s; }
CtorMap & FCtorMapBrace() { static CtorMap s{}; return s; }
CtorMap & FCtorMapDefault() { static CtorMap s; return s; }
std::map< int, int > & FMapBrace() { static std::map< int, int > s{}; return s; }
std::map< int, int > & FMapDefault() { static std::map< int, int > s; return s; }
const std::set< std::string_view > & FSetInitList() { static const std::set< std::string_view > s{ "a", "b" }; return s; }
const std::map< std::string, std::string > & FMapInitList() { static const std::map< std::string, std::string > s{ { "a", "b" } }; return s; }
const std::string & FString() { static const std::string s( 40, 'x' ); return s; }
const std::shared_ptr< const std::string > & FSharedPtr() { static const std::shared_ptr< const std::string > s = std::make_shared< const std::string >( 40, 'y' ); return s; }
AggThrower & FAggThrowerBrace() { static AggThrower s{}; return s; }
AggIntThrower & FAggIntThrowerBrace() { static AggIntThrower s{}; return s; }
AggThrower & FAggThrowerCopyBrace() { static AggThrower s = AggThrower{}; return s; }
AggThrower & FAggThrowerDefault() { static AggThrower s; return s; }
CtorThrower & FCtorThrowerBrace() { static CtorThrower s{}; return s; }
AggThrower & FAggThrowerCopyListEmpty() { static AggThrower s = {}; return s; }
AggIntThrower & FAggIntThrowerBraceValue() { static AggIntThrower s{ 1 }; return s; }
AggIntThrower & FAggIntThrowerCopyListValue() { static AggIntThrower s = { 1 }; return s; }
#if _MSVC_LANG >= 202002L
AggIntThrower & FAggIntThrowerParenValue() { static AggIntThrower s( 1 ); return s; } // C++20's aggregate initialisation from ( )
#endif
AggThrower * FAggThrowerArrayBrace() { static AggThrower a[ 2 ]{}; return a; }
AggThrower * FAggThrowerArrayCopyList() { static AggThrower a[ 2 ] = {}; return a; }
AggIntThrower & FAggIntThrowerCopyBraceValue() { static AggIntThrower s = AggIntThrower{ 1 }; return s; }
struct CtorIntThrower { int m_n; Thrower m_t; CtorIntThrower( int _n ) : m_n( _n ) {} };
CtorIntThrower & FCtorIntThrowerBraceValue() { static CtorIntThrower s{ 1 }; return s; }

enum class Way { Alloc, Ctor };
static bool g_fAnyHung = false;
static bool g_fAnySkipped = false;

// Calls _f once with its initialisation made to throw, then again on a thread of its own, and reports.
template < class F >
void Try( const char * _pszForm, Way _way, int _nAllocation, F _f )
{
  bool fThrew = false;
  if ( Way::Alloc == _way )
    g_nNewThrowsAt = _nAllocation;
  else
    g_fCtorThrows = true;
  try
  {
    _f();
  }
  catch ( ... )
  {
    fThrew = true;
  }
  g_nNewThrowsAt = 0;
  g_fCtorThrows  = false;

  auto pfDone = std::make_shared< std::atomic< bool > >( false ); // the thread may outlive this call
  auto pfBuilt = std::make_shared< std::atomic< bool > >( false );
  std::thread t( [ pfDone, pfBuilt, _way, _f ]
  {
    std::atomic< int > & rn = Way::Alloc == _way ? g_nNew : g_nThrowers;
    const int nBefore = rn;
    _f();
    *pfBuilt = rn != nBefore;
    *pfDone = true;
  } );
  for ( int n = 0; n < 200 && !*pfDone; ++n )
    std::this_thread::sleep_for( std::chrono::milliseconds( 10 ) );
  const bool fDone = *pfDone;
  if ( fDone )
  {
    t.join();
    if ( !*pfBuilt )
      g_fAnySkipped = true;
  }
  else
  {
    t.detach(); // blocked for good on the static's guard
    g_fAnyHung = true;
  }
  std::printf( "%-52s %-6s first call: %-9s second call: %s\n", _pszForm, Way::Alloc == _way ? "alloc" : "ctor",
               fThrew ? "threw" : "NO THROW", !fDone ? "HUNG" : *pfBuilt ? "initialised again" : "SKIPPED" );
  std::fflush( stdout );
}

int main()
{
  std::printf( "_MSC_FULL_VER %d\n", _MSC_FULL_VER );
  Try( "static AggMap s{};", Way::Alloc, 1, [] { (void)FAggMapBrace().m_map.size(); } );
  Try( "static const AggMap s{};", Way::Alloc, 1, [] { (void)FConstAggMapBrace().m_map.size(); } );
  Try( "static AggTwoMaps s{};", Way::Alloc, 1, [] { (void)FAggTwoMapsBrace().m_a.size(); } );
  Try( "static AggMap s = AggMap{};", Way::Alloc, 1, [] { (void)FAggMapCopyBrace().m_map.size(); } );
  Try( "static AggMap s = AggMap();", Way::Alloc, 1, [] { (void)FAggMapCopyParen().m_map.size(); } );
  Try( "static AggMap s;", Way::Alloc, 1, [] { (void)FAggMapDefault().m_map.size(); } );
  Try( "static CtorMap s{};", Way::Alloc, 1, [] { (void)FCtorMapBrace().m_map.size(); } );
  Try( "static CtorMap s;", Way::Alloc, 1, [] { (void)FCtorMapDefault().m_map.size(); } );
  Try( "static std::map< int, int > s{};", Way::Alloc, 1, [] { (void)FMapBrace().size(); } );
  Try( "static std::map< int, int > s;", Way::Alloc, 1, [] { (void)FMapDefault().size(); } );
  Try( "static const std::set< string_view > s{ ... };", Way::Alloc, 2, [] { (void)FSetInitList().size(); } );
  Try( "static const std::map< string, string > s{ ... };", Way::Alloc, 2, [] { (void)FMapInitList().size(); } );
  Try( "static const std::string s( 40, 'x' );", Way::Alloc, 1, [] { (void)FString().size(); } );
  Try( "static const std::shared_ptr< ... > s = ...;", Way::Alloc, 1, [] { (void)FSharedPtr()->size(); } );
  Try( "static AggThrower s{};", Way::Ctor, 0, [] { (void)FAggThrowerBrace().m_t.m_n; } );
  Try( "static AggIntThrower s{};", Way::Ctor, 0, [] { (void)FAggIntThrowerBrace().m_t.m_n; } );
  Try( "static AggThrower s = AggThrower{};", Way::Ctor, 0, [] { (void)FAggThrowerCopyBrace().m_t.m_n; } );
  Try( "static AggThrower s;", Way::Ctor, 0, [] { (void)FAggThrowerDefault().m_t.m_n; } );
  Try( "static CtorThrower s{};", Way::Ctor, 0, [] { (void)FCtorThrowerBrace().m_t.m_n; } );
  Try( "static AggThrower s = {};", Way::Ctor, 0, [] { (void)FAggThrowerCopyListEmpty().m_t.m_n; } );
  Try( "static AggIntThrower s{ 1 };", Way::Ctor, 0, [] { (void)FAggIntThrowerBraceValue().m_n; } );
  Try( "static AggIntThrower s = { 1 };", Way::Ctor, 0, [] { (void)FAggIntThrowerCopyListValue().m_n; } );
#if _MSVC_LANG >= 202002L
  Try( "static AggIntThrower s( 1 );", Way::Ctor, 0, [] { (void)FAggIntThrowerParenValue().m_n; } );
#endif
  Try( "static AggThrower a[ 2 ]{};", Way::Ctor, 0, [] { (void)FAggThrowerArrayBrace()->m_t.m_n; } );
  Try( "static AggThrower a[ 2 ] = {};", Way::Ctor, 0, [] { (void)FAggThrowerArrayCopyList()->m_t.m_n; } );
  Try( "static AggIntThrower s = AggIntThrower{ 1 };", Way::Ctor, 0, [] { (void)FAggIntThrowerCopyBraceValue().m_n; } );
  Try( "static CtorIntThrower s{ 1 };", Way::Ctor, 0, [] { (void)FCtorIntThrowerBraceValue().m_n; } );
  const bool fAny = g_fAnyHung || g_fAnySkipped;
  std::printf( "%s\n", fAny ? "A static whose initialisation threw was not initialised again: see HUNG or SKIPPED above."
                            : "Every static whose initialisation threw was initialised again." );
  std::fflush( stdout );
  std::_Exit( fAny ? 1 : 0 ); // not exit(): a thread blocked on a guard is still there
}
