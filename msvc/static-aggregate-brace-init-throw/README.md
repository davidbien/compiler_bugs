# MSVC: a function-local static of aggregate type, aggregate-initialised, is never initialised again after its initialisation throws

```cpp
struct Agg { std::map< int, int > m; };   // any aggregate whose initialisation can throw
Agg & F() { static Agg s{}; return s; }  // the first call throws ( say std::bad_alloc ): every later call hangs
```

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

## Tried

All x64, `/EHsc`. Every one shows it, for each of the hanging forms in the table ( `static Agg s( 1 );` only where
the language is C++20 or later ):

| Compiler | `_MSC_FULL_VER` | Flags |
| --- | --- | --- |
| MSVC 19.52 ( Visual Studio 2026, 18 ) | 195237029 | `/O2` and `/Od`; `/std:c++17`, `/std:c++20`, `/std:c++latest` |
| MSVC 19.42 ( Visual Studio 2022, 17 ) | 194234435 | `/O2` and `/Od`; `/std:c++17`; `/std:c++20` at `/O2` |
| MSVC 19.16 ( Visual Studio 2017's v141 toolset, installed with VS 2022 ) | 191627051 | `/O2` and `/Od`; `/std:c++17` |

None tried which does not show it. Not tried: x86 and ARM64 targets, `/Zc:threadSafeInit-`.

## Build and run

From a Developer Command Prompt ( x64 ):

```
cl /nologo /EHsc /std:c++20 /O2 repro.cpp
repro.exe
```

`repro.exe` makes each form's initialisation throw once, calls it again on a thread of its own, and prints one line a
form; a second call which has not returned in two seconds is `HUNG`. It exits 1 where any form hung, 0 where none
did. With 19.52:

```
_MSC_FULL_VER 195237029
static AggMap s{};                                   alloc  first call: threw     second call: HUNG
static const AggMap s{};                             alloc  first call: threw     second call: HUNG
static AggTwoMaps s{};                               alloc  first call: threw     second call: HUNG
static AggMap s = AggMap{};                          alloc  first call: threw     second call: returned
static AggMap s = AggMap();                          alloc  first call: threw     second call: returned
static AggMap s;                                     alloc  first call: threw     second call: returned
static CtorMap s{};                                  alloc  first call: threw     second call: returned
static CtorMap s;                                    alloc  first call: threw     second call: returned
static std::map< int, int > s{};                     alloc  first call: threw     second call: returned
static std::map< int, int > s;                       alloc  first call: threw     second call: returned
static const std::set< string_view > s{ ... };       alloc  first call: threw     second call: returned
static const std::map< string, string > s{ ... };    alloc  first call: threw     second call: returned
static const std::string s( 40, 'x' );               alloc  first call: threw     second call: returned
static const std::shared_ptr< ... > s = ...;         alloc  first call: threw     second call: returned
static AggThrower s{};                               ctor   first call: threw     second call: HUNG
static AggIntThrower s{};                            ctor   first call: threw     second call: HUNG
static AggThrower s = AggThrower{};                  ctor   first call: threw     second call: returned
static AggThrower s;                                 ctor   first call: threw     second call: returned
static CtorThrower s{};                              ctor   first call: threw     second call: returned
static AggThrower s = {};                            ctor   first call: threw     second call: HUNG
static AggIntThrower s{ 1 };                         ctor   first call: threw     second call: HUNG
static AggIntThrower s = { 1 };                      ctor   first call: threw     second call: HUNG
static AggIntThrower s( 1 );                         ctor   first call: threw     second call: HUNG
static AggThrower a[ 2 ]{};                          ctor   first call: threw     second call: HUNG
static AggThrower a[ 2 ] = {};                       ctor   first call: threw     second call: HUNG
static AggIntThrower s = AggIntThrower{ 1 };         ctor   first call: threw     second call: returned
static CtorIntThrower s{ 1 };                        ctor   first call: threw     second call: returned
A static whose initialisation threw was not initialised again: see HUNG above.
```

`alloc`: the aggregate's member allocates and `operator new` ( replaced in `repro.cpp` ) throws `std::bad_alloc` once.
`ctor`: the aggregate's member's default constructor throws once; nothing allocates.

## Working around it

Initialise the static from a temporary of its type - `static T s = T{};`, `static T s = T{ 1 };` - or give `T` a
constructor. Each is initialised again after a throw. For an array: default-initialise it ( `static T a[ 2 ];` ),
make it a `std::array` initialised from a temporary ( `static std::array< T, 2 > a = std::array< T, 2 >{};` ), or put
it in a class with a constructor - each tried, each initialised again.

## Reported

Not yet.
