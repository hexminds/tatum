%ifenv TATUM_TEST_ENV
    db 1
%else
    db 2
%endif
%ifnenv TATUM_TEST_ENV
    db 3
%elifenv TATUM_TEST_ENV
    db 4
%endif
