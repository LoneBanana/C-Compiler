// Testbench for the generated module: prints every `out` and the result.
//   iverilog -o sim verilog/tb.v bin/prog.v && vvp sim +in=5
`timescale 1ns/1ns
module tb;
    reg         clk = 0;
    reg         rst = 1;
    reg  [31:0] in_port = 0;
    wire [31:0] out_port, result;
    wire        out_valid, done;
    integer     cycles = 0;
    integer     limit;    // +max=N gives up after N cycles

    top dut (.clk(clk), .rst(rst), .in_port(in_port), .out_port(out_port),
             .out_valid(out_valid), .done(done), .result(result));

    always #5 clk = ~clk;

    initial begin
        if (!$value$plusargs("in=%d", in_port)) in_port = 0;
        if (!$value$plusargs("max=%d", limit)) limit = 10000000;
        repeat (2) @(negedge clk);
        rst = 0;
    end

    always @(negedge clk) if (!rst) begin
        cycles = cycles + 1;
        if (out_valid) $display("out %0d", $signed(out_port));
        if (done) begin
            $display("done: result %0d after %0d cycles", $signed(result), cycles);
            $finish;
        end
        if (cycles > limit) begin
            $display("timeout");
            $finish;
        end
    end
endmodule
