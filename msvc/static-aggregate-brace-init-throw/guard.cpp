// The two forms side by side, for their code: cl /nologo /EHsc /std:c++20 /O2 /c /FAs guard.cpp writes guard.asm.
// Brace() gets no exception-handling data and no call of _Init_thread_abort; CopyBrace() gets both.
struct Thrower { int m_n = 0; Thrower(); };
struct AggThrower { Thrower m_t; };
AggThrower & Brace() { static AggThrower s{}; return s; }
AggThrower & CopyBrace() { static AggThrower s = AggThrower{}; return s; }
