using System;
var own = new string('b', 32);
foreach (var value in new[] { "", own, own.ToUpperInvariant(), new string('0',31),
                              new string('a',33), new string('ａ',32), new string('z',32) })
    if (InviteCode.Problem(value, own) == null)
        throw new Exception("Invalid or local code was accepted");
if (InviteCode.Problem("0123456789abcdef0123456789ABCDEF", own) != null)
    throw new Exception("Valid peer code was rejected");
Console.WriteLine("Invite code checks passed.");
