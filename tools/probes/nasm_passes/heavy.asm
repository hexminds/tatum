bits 32
%assign i 0
%rep 300000
  %if (i % 3) == 0
    %assign i i+1
  %else
    %assign i i+1
  %endif
  mov eax, i
%endrep
