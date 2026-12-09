# MSVC: a function-local static of aggregate type, aggregate-initialised, is never initialised again after its initialisation throws

## Summary

- **Impact:** an exception which the program catches and recovers from - `std::bad_alloc`, or any member constructor
  which throws - becomes a permanent hang of every later caller of the function, on any thread. Nothing is reported.
- **What it breaks:** [stmt.dcl]/4, and Microsoft's own page on `/Zc:threadSafeInit`: "If an exception is thrown during
  initialization, the variable is considered uninitialized, and initialization is re-attempted the next time control
  passes through the declaration."
- **The cause, in the code generated:** a function-local static of aggregate type, aggregate-initialised
  ( `static Agg s{};`, `= { ... }`, ... ), gets no exception-handling data and no call of `_Init_thread_abort`, so a
  throw from its initialisation leaves its guard held.
- **Affected:** MSVC 19.16, 19.42 and 19.52, x64 and x86, `/O2` and `/Od`, C++17 and C++20. With
  `/Zc:threadSafeInit-` the same forms do not hang but are skipped: the next call returns the static uninitialised.

## The smallest program

`minimal.cpp`:

```cpp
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
```

```
cl /nologo /EHsc /O2 minimal.cpp
minimal.exe
```

With 19.52.37029 ( x64 ):

```
first call: threw
second call: HUNG
```

Written `static Agg s = Agg{};` instead, it prints `second call: retried` ( with and without `/Zc:threadSafeInit-` ).

## Expected

[stmt.dcl]/4 ( C++17 [stmt.dcl]/4, C++20 [stmt.dcl]/4 ): "If the initialization exits by throwing an exception, the
initialization is not complete, so it will be tried again the next time control enters the declaration."

## Actual

When a function-local static of **aggregate** type is initialised by **aggregate initialisation** - `static T s{};`,
`static T s{ 1 };`, `static T s = {};`, `static T s = { 1 };`, C++20's `static T s( 1 );`, or an array
`static T a[ 2 ]{};` / `= {};` - `const` or not, and that initialisation throws, the static's guard is left marked
"being initialised". The next call - on the same thread or another - waits on the guard for ever
( `_Init_thread_header` never returns ).

It needs nothing but an aggregate whose initialisation throws: a member which allocates ( `std::map` ) when
`operator new` throws, or a member whose own default constructor throws, with no allocation at all.

The static initialised from a temporary of its type ( `static T s = T{ 1 };` ), default-initialised, or of a class
with a constructor, is initialised again, as the standard requires:

| Form | After a throw |
| --- | --- |
| `static Agg s{};` | **hangs** |
| `static const Agg s{};` | **hangs** |
| `static Agg s = {};` | **hangs** |
| `static Agg s{ 1 };` | **hangs** |
| `static Agg s = { 1 };` | **hangs** |
| `static Agg s( 1 );` ( C++20 ) | **hangs** |
| `static Agg a[ 2 ]{};` | **hangs** |
| `static Agg a[ 2 ] = {};` | **hangs** |
| `static Agg s = Agg{};` | initialised again |
| `static Agg s = Agg{ 1 };` | initialised again |
| `static Agg s = Agg();` | initialised again |
| `static Agg s;` ( default-initialisation ) | initialised again |
| `static T s{};` and `static T s{ 1 };` where `T` has a user-provided constructor | initialised again |
| `static std::map< int, int > s{};` and `s;` | initialised again |
| `static const std::set< std::string_view > s{ "a", "b" };` | initialised again |
| `static const std::map< std::string, std::string > s{ { "a", "b" } };` | initialised again |
| `static const std::string s( 40, 'x' );` | initialised again |
| `static const std::shared_ptr< const std::string > s = std::make_shared< ... >( ... );` | initialised again |

### The code generated

`guard.cpp` holds the two forms side by side, `Brace()` ( `static AggThrower s{};` ) and `CopyBrace()`
( `static AggThrower s = AggThrower{};` ), where `AggThrower` is an aggregate whose one member's constructor is
defined elsewhere. Compiled with `cl /nologo /EHsc /std:c++20 /O2 /c /FAs guard.cpp`, 19.52.37029:

- `CopyBrace()` has exception-handling data and an unwind funclet which releases the guard:

  ```
  $unwind$?CopyBrace@@YAAEAUAggThrower@@XZ DD 020611H
          DD      030023206H
          DD      imagerel __CxxFrameHandler4
          DD      imagerel $cppxdata$?CopyBrace@@YAAEAUAggThrower@@XZ
  ...
  ?dtor$0@?0??CopyBrace@@YAAEAUAggThrower@@XZ@4HA PROC   ; `CopyBrace'::`1'::dtor$0
          lea     rcx, OFFSET FLAT:?$TSS0@?1??CopyBrace@@YAAEAUAggThrower@@XZ@4HA
          jmp     _Init_thread_abort
  ```

- `Brace()` has neither: its unwind entry names no handler, and nothing calls `_Init_thread_abort` for its guard. The
  constructor is called between `_Init_thread_header` and `_Init_thread_footer` exactly as in `CopyBrace()`, so an
  exception from it leaves the guard as `_Init_thread_header` set it:

  ```
  $unwind$?Brace@@YAAEAUAggThrower@@XZ DD 020601H
          DD      030023206H
  ...
  $LN9@Brace:
          lea     rcx, OFFSET FLAT:?$TSS0@?1??Brace@@YAAEAUAggThrower@@XZ@4HA
          call    _Init_thread_header
          cmp     DWORD PTR ?$TSS0@?1??Brace@@YAAEAUAggThrower@@XZ@4HA, -1
          jne     SHORT $LN4@Brace
          lea     rbx, OFFSET FLAT:?s@?1??Brace@@YAAEAUAggThrower@@XZ@4U2@A
          mov     rcx, rbx
          call    ??0Thrower@@QEAA@XZ                     ; Thrower::Thrower
          lea     rcx, OFFSET FLAT:?$TSS0@?1??Brace@@YAAEAUAggThrower@@XZ@4HA
          call    _Init_thread_footer
  ```

The same on every compiler and flag tried ( `cl /nologo /EHsc /std:c++17 /c /FAs guard.cpp`; 19.52 and 19.42 at
`/std:c++20` as well, the same answers ):

| Compiler | Flags | `Brace()`: its unwind data names a handler | `Brace()`: `_Init_thread_abort` for its guard | `CopyBrace()`: a handler | `CopyBrace()`: `_Init_thread_abort` |
| --- | --- | --- | --- | --- | --- |
| 19.52.37029 x64 | `/O2` | no | no | `__CxxFrameHandler4` | yes |
| 19.52.37029 x64 | `/Od` | no | no | `__CxxFrameHandler4` | yes |
| 19.42.34435 x64 | `/O2` | no | no | `__CxxFrameHandler4` | yes |
| 19.42.34435 x64 | `/Od` | no | no | `__CxxFrameHandler4` | yes |
| 19.16.27051 x64 | `/O2` | no | no | `__CxxFrameHandler3` | yes |
| 19.16.27051 x64 | `/Od` | no | no | `__CxxFrameHandler3` | yes |
| 19.52.37029 x86 | `/O2` | no ( no `__ehfuncinfo` ) | no | `___CxxFrameHandler3` | yes |
| 19.52.37029 x86 | `/Od` | no ( no `__ehfuncinfo` ) | no | `___CxxFrameHandler3` | yes |

19.42.34435's `Brace()`, `cl /nologo /EHsc /std:c++20 /O2 /c /FAs guard.cpp`, the same as 19.52's:

```
$unwind$?Brace@@YAAEAUAggThrower@@XZ DD 020601H
        DD      030023206H
...
$LN9@Brace:
        lea     rcx, OFFSET FLAT:?$TSS0@?1??Brace@@YAAEAUAggThrower@@XZ@4HA
        call    _Init_thread_header
        cmp     DWORD PTR ?$TSS0@?1??Brace@@YAAEAUAggThrower@@XZ@4HA, -1
        jne     SHORT $LN4@Brace
        lea     rbx, OFFSET FLAT:?s@?1??Brace@@YAAEAUAggThrower@@XZ@4U2@A
        mov     rcx, rbx
        call    ??0Thrower@@QEAA@XZ                     ; Thrower::Thrower
        lea     rcx, OFFSET FLAT:?$TSS0@?1??Brace@@YAAEAUAggThrower@@XZ@4HA
        call    _Init_thread_footer
```

## Tried

All `/EHsc`, x64 but for the last row. Every one shows it, for each of the hanging forms in the table
( `static Agg s( 1 );` only where the language is C++20 or later ):

| Compiler | `_MSC_FULL_VER` | Flags |
| --- | --- | --- |
| MSVC 19.52 ( Visual Studio 2026, 18 ) | 195237029 | `/O2` and `/Od`; `/std:c++17`, `/std:c++20`, `/std:c++latest` |
| MSVC 19.42 ( Visual Studio 2022, 17 ) | 194234435 | `/O2` and `/Od`; `/std:c++17`; `/std:c++20` at `/O2` |
| MSVC 19.16 ( Visual Studio 2017's v141 toolset, installed with VS 2022 ) | 191627051 | `/O2` and `/Od`; `/std:c++17` |
| MSVC 19.52, x86 target ( `vcvarsamd64_x86.bat` ) | 195237029 | `/O2` and `/Od` ( the listings ); `/std:c++20 /O2` ( `repro.exe`: the same 11 forms hang ) |

None tried which does not show it. Not tried: ARM64 ( its compiler is not installed here ).

### With `/Zc:threadSafeInit-`

Without the thread-safe guard nothing waits, so nothing hangs - but the same forms are not initialised again either:
the second call returns at once, and the static's constructors are never run. 19.52, x64 and x86, `/O2`: `repro.exe`
reports `SKIPPED` for the 11 forms it reports `HUNG` with the guard, and every other form initialised again;
`minimal.exe` prints `second call: returned, the static NOT initialised`.

## Build and run

From a Developer Command Prompt ( x64 ):

```
cl /nologo /EHsc /std:c++20 /O2 repro.cpp
repro.exe
```

`repro.exe` makes each form's initialisation throw once, calls it again on a thread of its own, and prints one line a
form; a second call which has not returned in two seconds is `HUNG`, one which returned without initialising the
static ( no allocation, no constructor run ) is `SKIPPED`. It exits 1 where any form hung or was skipped, 0 where every
form was initialised again. With 19.52 ( x64; x86 prints the same ):

```
_MSC_FULL_VER 195237029
static AggMap s{};                                   alloc  first call: threw     second call: HUNG
static const AggMap s{};                             alloc  first call: threw     second call: HUNG
static AggTwoMaps s{};                               alloc  first call: threw     second call: HUNG
static AggMap s = AggMap{};                          alloc  first call: threw     second call: initialised again
static AggMap s = AggMap();                          alloc  first call: threw     second call: initialised again
static AggMap s;                                     alloc  first call: threw     second call: initialised again
static CtorMap s{};                                  alloc  first call: threw     second call: initialised again
static CtorMap s;                                    alloc  first call: threw     second call: initialised again
static std::map< int, int > s{};                     alloc  first call: threw     second call: initialised again
static std::map< int, int > s;                       alloc  first call: threw     second call: initialised again
static const std::set< string_view > s{ ... };       alloc  first call: threw     second call: initialised again
static const std::map< string, string > s{ ... };    alloc  first call: threw     second call: initialised again
static const std::string s( 40, 'x' );               alloc  first call: threw     second call: initialised again
static const std::shared_ptr< ... > s = ...;         alloc  first call: threw     second call: initialised again
static AggThrower s{};                               ctor   first call: threw     second call: HUNG
static AggIntThrower s{};                            ctor   first call: threw     second call: HUNG
static AggThrower s = AggThrower{};                  ctor   first call: threw     second call: initialised again
static AggThrower s;                                 ctor   first call: threw     second call: initialised again
static CtorThrower s{};                              ctor   first call: threw     second call: initialised again
static AggThrower s = {};                            ctor   first call: threw     second call: HUNG
static AggIntThrower s{ 1 };                         ctor   first call: threw     second call: HUNG
static AggIntThrower s = { 1 };                      ctor   first call: threw     second call: HUNG
static AggIntThrower s( 1 );                         ctor   first call: threw     second call: HUNG
static AggThrower a[ 2 ]{};                          ctor   first call: threw     second call: HUNG
static AggThrower a[ 2 ] = {};                       ctor   first call: threw     second call: HUNG
static AggIntThrower s = AggIntThrower{ 1 };         ctor   first call: threw     second call: initialised again
static CtorIntThrower s{ 1 };                        ctor   first call: threw     second call: initialised again
A static whose initialisation threw was not initialised again: see HUNG or SKIPPED above.
```

`alloc`: the aggregate's member allocates and `operator new` ( replaced in `repro.cpp` ) throws `std::bad_alloc` once.
`ctor`: the aggregate's member's default constructor throws once; nothing allocates.

## Working around it

Initialise the static from a temporary of its type - `static T s = T{};`, `static T s = T{ 1 };` - or give `T` a
constructor. Each is initialised again after a throw. For an array: default-initialise it ( `static T a[ 2 ];` ),
make it a `std::array` initialised from a temporary ( `static std::array< T, 2 > a = std::array< T, 2 >{};` ), or put
it in a class with a constructor - each tried, each initialised again.

## Related

Microsoft KB 246550, "BUG: Local Static Variables Not Reinitialized After an Exception" ( Visual C++ 6.0; archived at
https://ftp.zx.net.nz/pub/archive/ftp.microsoft.com/MISC/KB/en-us/246/550.HTM ): there a static of a class whose
constructor threw was skipped on the next call, not hung - the same rule broken another way, 25 years ago.

## Reported

To Microsoft on Visual Studio Developer Community, 9 Dec 2026: https://developercommunity.visualstudio.com/t/MSVC-C-function-local-aggregate-static/11192754
( ticket 11192754 ). No earlier report of it was found there.
