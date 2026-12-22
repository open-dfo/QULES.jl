/* A library without the QULES exports, for the test of a failing Runtime. */
#ifdef _WIN32
__declspec(dllexport)
#endif
int qules_test_stub(void) { return 0; }
